// SPDX-License-Identifier: GPL-2.0
/*
 * Battery voltage and temperature through the measuring converter (AUXADC) of the MediaTek
 * MT6328 power-management chip, and the battery's current through its current gauge (FGADC).
 *
 * Register addresses, the request sequence and the scaling follow MediaTek's 3.18 vendor code
 * (drivers/misc/mediatek/power/mt6735/pmic_auxadc.c and battery_meter_hal.c). The thermistor
 * values and the gauge's correction are those of the ASUS ZenFone 3 Max, from the device tree of
 * its stock kernel.
 */

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/math64.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>

#define MT6328_TOP_CLKSQ		0x028a
#define  MT6328_CLKSQ_EN_AUX_AP		BIT(8)
#define MT6328_AUXADC_ADC3		0x0e06	/* channel 3 */
#define MT6328_AUXADC_ADC23		0x0e2e	/* channel 0, requested by the processor */
#define  MT6328_ADC_READY		BIT(15)
#define  MT6328_ADC_OUT_15BIT		GENMASK(14, 0)
#define  MT6328_ADC_OUT_12BIT		GENMASK(11, 0)
#define MT6328_AUXADC_RQST0_SET		0x0e8a
#define MT6328_AUXADC_CON0		0x0e94
#define  MT6328_AUXADC_CK_AON		BIT(15)
#define MT6328_AUXADC_CON12		0x0eb0
#define  MT6328_VBUF_EN			BIT(7)

#define MT6328_CHR_CON7			0x0f56
#define  MT6328_BATON_TDET_EN		BIT(2)
#define  MT6328_BATON_EN		BIT(0)

/* the current gauge: a converter across the resistor in the battery's ground line */
#define MT6328_TOP_CKPDN_CON2_CLR	0x024c
#define  MT6328_FGADC_CK_PDN		GENMASK(3, 2)
#define MT6328_FGADC_CON0		0x0ca4
#define  MT6328_FG_RUN_MASK		GENMASK(7, 0)
#define  MT6328_FG_RUN			0x29	/* on, current mode, self-calibrating, 32 kHz clock */
#define  MT6328_FG_CMD_MASK		GENMASK(15, 8)
#define  MT6328_FG_SW_READ_PRE		BIT(9)
#define  MT6328_FG_LATCHDATA_ST		BIT(10)
#define  MT6328_FG_SW_CLEAR		BIT(11)
#define MT6328_FGADC_CON7		0x0cb2	/* the copy of the running current */
#define MT6328_FGADC_CON11		0x0cba
#define  MT6328_FG_OSR_MASK		GENMASK(3, 0)
#define  MT6328_FG_OSR			8

/* one step is 158.122 uA across 20 mOhm; this board has 10 mOhm and the vendor's correction, 77 % */
#define MT6328_FG_STEP_NA		(158122 * 20 / 10 * 77 / 100)

#define MT6328_CH_BATSNS		0
#define MT6328_CH_BATON			3

/* 15-bit result of a 1.8 V range behind a 1:3 divider */
#define MT6328_BATSNS_FULL_UV		(3 * 1800000ULL)

/* the battery's thermistor hangs between the BATON input and ground, pulled up to 1.8 V */
#define MT6328_BATON_FULL_MV		1800
#define MT6328_BATON_PULL_UP_OHM	61900

/* thermistor resistance in ohms every 5 degrees from -20 to 60 degrees Celsius */
static const int mt6328_ntc_ohm[] = {
	388154, 360850, 271697, 206463, 158214, 122259, 95227, 74730, 59065,
	47000, 37643, 30334, 24591, 20048, 16433, 13539, 11210,
};
#define MT6328_NTC_FIRST_DECIC		(-200)
#define MT6328_NTC_STEP_DECIC		50

struct mt6328_battery {
	struct regmap *map;
	struct mutex lock;
};

/* One conversion of a channel; the result register differs per channel */
static int mt6328_battery_convert(struct mt6328_battery *bat, unsigned int channel,
				  unsigned int reg, unsigned int *val)
{
	int ret;

	mutex_lock(&bat->lock);

	ret = regmap_set_bits(bat->map, MT6328_AUXADC_CON0, MT6328_AUXADC_CK_AON);
	if (!ret)
		ret = regmap_set_bits(bat->map, MT6328_AUXADC_CON12, MT6328_VBUF_EN);
	if (!ret)
		ret = regmap_set_bits(bat->map, MT6328_TOP_CLKSQ, MT6328_CLKSQ_EN_AUX_AP);
	if (!ret)
		ret = regmap_write(bat->map, MT6328_AUXADC_RQST0_SET, BIT(channel));
	if (!ret) {
		udelay(50);
		ret = regmap_read_poll_timeout(bat->map, reg, *val,
					       *val & MT6328_ADC_READY, 1000, 100000);
	}

	mutex_unlock(&bat->lock);
	return ret;
}

static int mt6328_battery_read_uv(struct mt6328_battery *bat, int *uv)
{
	unsigned int val;
	int ret;

	ret = mt6328_battery_convert(bat, MT6328_CH_BATSNS, MT6328_AUXADC_ADC23, &val);
	if (ret)
		return ret;

	*uv = div_u64((val & MT6328_ADC_OUT_15BIT) * MT6328_BATSNS_FULL_UV, 32768);
	return 0;
}

/* Temperature in tenths of a degree Celsius, interpolated in the thermistor table */
static int mt6328_battery_read_temp(struct mt6328_battery *bat, int *decic)
{
	unsigned int val;
	int mv, ohm, i, ret;

	ret = mt6328_battery_convert(bat, MT6328_CH_BATON, MT6328_AUXADC_ADC3, &val);
	if (ret)
		return ret;

	mv = (val & MT6328_ADC_OUT_12BIT) * MT6328_BATON_FULL_MV / 4096;
	if (mv >= MT6328_BATON_FULL_MV - 10)
		return -ENODATA;	/* no thermistor: no battery, or its contact is open */
	ohm = MT6328_BATON_PULL_UP_OHM * mv / (MT6328_BATON_FULL_MV - mv);

	for (i = 1; i < ARRAY_SIZE(mt6328_ntc_ohm) - 1; i++)
		if (ohm > mt6328_ntc_ohm[i])
			break;
	/* between entries i - 1 and i; beyond the table the last slope is carried on */
	*decic = MT6328_NTC_FIRST_DECIC + i * MT6328_NTC_STEP_DECIC -
		 (ohm - mt6328_ntc_ohm[i]) * MT6328_NTC_STEP_DECIC /
		 (mt6328_ntc_ohm[i - 1] - mt6328_ntc_ohm[i]);
	return 0;
}

/* Battery current in microamperes, positive while the battery is charged */
static int mt6328_battery_read_ua(struct mt6328_battery *bat, int *ua)
{
	unsigned int val, raw;
	int ret;

	mutex_lock(&bat->lock);

	/* ask for a copy of the running value, read it, release the copy */
	ret = regmap_update_bits(bat->map, MT6328_FGADC_CON0, MT6328_FG_CMD_MASK,
				 MT6328_FG_SW_READ_PRE);
	if (!ret)
		ret = regmap_read_poll_timeout(bat->map, MT6328_FGADC_CON0, val,
					       val & MT6328_FG_LATCHDATA_ST, 1000, 100000);
	if (!ret)
		ret = regmap_read(bat->map, MT6328_FGADC_CON7, &raw);
	regmap_update_bits(bat->map, MT6328_FGADC_CON0, MT6328_FG_CMD_MASK, MT6328_FG_SW_CLEAR);
	regmap_read_poll_timeout(bat->map, MT6328_FGADC_CON0, val,
				 !(val & MT6328_FG_LATCHDATA_ST), 1000, 100000);
	regmap_update_bits(bat->map, MT6328_FGADC_CON0, MT6328_FG_CMD_MASK, 0);

	mutex_unlock(&bat->lock);
	if (ret)
		return ret;

	*ua = div_s64((s64)(s16)raw * MT6328_FG_STEP_NA, 1000);
	return 0;
}

static int mt6328_battery_get_property(struct power_supply *psy,
				       enum power_supply_property psp,
				       union power_supply_propval *val)
{
	struct mt6328_battery *bat = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		return mt6328_battery_read_uv(bat, &val->intval);
	case POWER_SUPPLY_PROP_TEMP:
		return mt6328_battery_read_temp(bat, &val->intval);
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		return mt6328_battery_read_ua(bat, &val->intval);
	default:
		return -EINVAL;
	}
}

static const enum power_supply_property mt6328_battery_properties[] = {
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_CURRENT_NOW,
};

static const struct power_supply_desc mt6328_battery_desc = {
	.name = "mt6328-battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = mt6328_battery_properties,
	.num_properties = ARRAY_SIZE(mt6328_battery_properties),
	.get_property = mt6328_battery_get_property,
};

static int mt6328_battery_probe(struct platform_device *pdev)
{
	struct mt6397_chip *pmic = dev_get_drvdata(pdev->dev.parent);
	struct power_supply_config cfg = {};
	struct mt6328_battery *bat;
	struct power_supply *psy;
	int uv, decic = 0, ret;

	bat = devm_kzalloc(&pdev->dev, sizeof(*bat), GFP_KERNEL);
	if (!bat)
		return -ENOMEM;

	bat->map = pmic->regmap;
	ret = devm_mutex_init(&pdev->dev, &bat->lock);
	if (ret)
		return ret;

	ret = mt6328_battery_read_uv(bat, &uv);
	if (ret)
		return dev_err_probe(&pdev->dev, ret, "no battery voltage reading\n");

	/* switch the thermistor's pull-up and its input on */
	ret = regmap_set_bits(bat->map, MT6328_CHR_CON7,
			      MT6328_BATON_TDET_EN | MT6328_BATON_EN);
	if (ret)
		return ret;
	mt6328_battery_read_temp(bat, &decic);

	/* the current gauge: the bootloader leaves it running like this; not to depend on that */
	regmap_write(bat->map, MT6328_TOP_CKPDN_CON2_CLR, MT6328_FGADC_CK_PDN);
	regmap_update_bits(bat->map, MT6328_FGADC_CON0, MT6328_FG_RUN_MASK, MT6328_FG_RUN);
	regmap_update_bits(bat->map, MT6328_FGADC_CON11, MT6328_FG_OSR_MASK, MT6328_FG_OSR);

	cfg.drv_data = bat;
	psy = devm_power_supply_register(&pdev->dev, &mt6328_battery_desc, &cfg);
	if (IS_ERR(psy))
		return PTR_ERR(psy);

	dev_info(&pdev->dev, "battery at %d mV, %d.%d C\n", uv / 1000, decic / 10, abs(decic) % 10);
	return 0;
}

static struct platform_driver mt6328_battery_driver = {
	.driver = {
		.name = "mt6328-battery",
	},
	.probe = mt6328_battery_probe,
};
module_platform_driver(mt6328_battery_driver);

MODULE_ALIAS("platform:mt6328-battery");
MODULE_DESCRIPTION("MediaTek MT6328 battery voltage, temperature and current driver");
MODULE_LICENSE("GPL");
