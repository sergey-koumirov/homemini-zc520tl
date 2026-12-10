// SPDX-License-Identifier: GPL-2.0
/*
 * onsemi NCP1854 switching battery charger.
 *
 * The chip runs its own charge cycle; this driver sets the limits, switches charging on,
 * reports the state and reads the status every ten seconds. It also stops charging while
 * the battery is colder or hotter than allowed, if a battery driver reports a temperature.
 *
 * Register layout, value tables and the start-up sequence follow MediaTek's vendor driver
 * for the same chip (drivers/misc/mediatek/power/mt6735/ncp1854.c and charging_hw_ncp1854.c
 * in the 3.18 kernel of the ASUS ZenFone 3 Max). The chip's own datasheet was not at hand;
 * that of its sister NCP1855, with the same registers, was read later.
 */

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/devm-helpers.h>
#include <linux/i2c.h>
#include <linux/limits.h>
#include <linux/minmax.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/power_supply.h>
#include <linux/property.h>
#include <linux/reboot.h>
#include <linux/regmap.h>
#include <linux/sysfs.h>
#include <linux/workqueue.h>

#define NCP1854_STATUS			0x00
#define  NCP1854_STATE			GENMASK(7, 4)
#define NCP1854_CTRL1			0x01
#define  NCP1854_CHG_EN			BIT(6)
#define  NCP1854_TJ_WARN_OPT		BIT(3)
#define  NCP1854_INT_MASK		BIT(0)
#define NCP1854_CTRL2			0x02
#define  NCP1854_CHGTO_DIS		BIT(6)
#define  NCP1854_TRANS_EN		BIT(4)
#define  NCP1854_IINSET_PIN_EN		BIT(2)
#define  NCP1854_IINLIM_EN		BIT(1)
#define  NCP1854_AICL_EN		BIT(0)
/* three interrupt registers; reading them clears them */
#define NCP1854_INT_FIRST		0x03
#define NCP1854_INT_COUNT		3
#define NCP1854_VBAT_SET		0x0e
#define  NCP1854_CTRL_VBAT		GENMASK(5, 0)
#define NCP1854_IBAT_SET		0x0f
#define  NCP1854_ICHG_HIGH		BIT(7)
#define  NCP1854_IEOC			GENMASK(6, 4)
#define  NCP1854_ICHG			GENMASK(3, 0)
#define NCP1854_MISC_SET		0x10
#define  NCP1854_IWEAK			GENMASK(6, 5)
#define  NCP1854_CTRL_VFET		GENMASK(4, 2)
#define  NCP1854_IINLIM			GENMASK(1, 0)
#define NCP1854_IINLIM_SET		0x11
#define  NCP1854_IINLIM_TA		GENMASK(7, 4)
#define NCP1854_MAX_REG			0x12

/*
 * Charger states. The vendor driver names 6 (done) and 8 to 10 (weak battery). Seen on the
 * phone: 4 while it charges, and 11 both with charging switched off by CHG_EN and at start,
 * with interrupt flags pending, until those flags were read. The others are from memory of
 * the datasheet.
 */
enum {
	NCP1854_STATE_OFF = 0,
	NCP1854_STATE_STANDBY,
	NCP1854_STATE_SAFE,
	NCP1854_STATE_PRE,
	NCP1854_STATE_CC,
	NCP1854_STATE_CV,
	NCP1854_STATE_DONE,
	NCP1854_STATE_DPP,
	NCP1854_STATE_WEAK_WAIT,
	NCP1854_STATE_WEAK_SAFE,
	NCP1854_STATE_WEAK_CHARGE,
	NCP1854_STATE_HALTED,
	/* 12 to 15: boost (the chip feeds the USB port) */
};

#define NCP1854_VBAT_MIN_UV		3300000
#define NCP1854_VBAT_STEP_UV		25000
#define NCP1854_VBAT_MAX_UV		4475000
#define NCP1854_ICHG_MIN_UA		450000
#define NCP1854_ICHG_MAX_UA		1900000
#define NCP1854_IEOC_MIN_UA		100000
#define NCP1854_IEOC_STEP_UA		25000
#define NCP1854_IIN_TA_MIN_UA		600000
#define NCP1854_IIN_TA_MAX_UA		2000000

#define NCP1854_POLL			(10 * HZ)

/* the power supply asked for the battery's temperature, in tenths of a degree Celsius */
#define NCP1854_BATTERY			"mt6328-battery"
/* charging limits when the battery description gives none, and the way back in */
#define NCP1854_TEMP_MIN		0
#define NCP1854_TEMP_MAX		450
#define NCP1854_TEMP_HYST		30
/* where MediaTek's 3.18 kernel shuts down, used when the battery description gives no level */
#define NCP1854_VOLT_MIN_UV		3400000
#define NCP1854_LOW_POLLS		3
/* so many readings in a row the battery's own current has to be under the end-of-charge level */
#define NCP1854_FULL_POLLS		3

struct ncp1854 {
	struct device *dev;
	struct regmap *map;
	struct power_supply *psy;
	struct delayed_work poll;
	unsigned int state;
	int temp_min;
	int temp_max;
	int health;
	bool no_temp_told;
	int volt_min;
	unsigned int low_polls;
	unsigned int full_polls;
	bool full;
};

static const struct regmap_config ncp1854_regmap = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = NCP1854_MAX_REG,
};

static int ncp1854_get_state(struct ncp1854 *chg, unsigned int *state)
{
	unsigned int val;
	int ret;

	ret = regmap_read(chg->map, NCP1854_STATUS, &val);
	if (ret)
		return ret;

	*state = FIELD_GET(NCP1854_STATE, val);
	return 0;
}

/* Battery regulation voltage: 3.3 V in steps of 25 mV */
static int ncp1854_set_vbat(struct ncp1854 *chg, int uv)
{
	uv = clamp(uv, NCP1854_VBAT_MIN_UV, NCP1854_VBAT_MAX_UV);

	return regmap_update_bits(chg->map, NCP1854_VBAT_SET, NCP1854_CTRL_VBAT,
				  (uv - NCP1854_VBAT_MIN_UV) / NCP1854_VBAT_STEP_UV);
}

static int ncp1854_get_vbat(struct ncp1854 *chg, int *uv)
{
	unsigned int val;
	int ret;

	ret = regmap_read(chg->map, NCP1854_VBAT_SET, &val);
	if (ret)
		return ret;

	*uv = NCP1854_VBAT_MIN_UV + FIELD_GET(NCP1854_CTRL_VBAT, val) * NCP1854_VBAT_STEP_UV;
	return 0;
}

/* Charge current: 450 mA, then 500 mA to 1.9 A in steps of 100 mA */
static int ncp1854_set_ichg(struct ncp1854 *chg, int ua)
{
	unsigned int code = 0;

	ua = clamp(ua, NCP1854_ICHG_MIN_UA, NCP1854_ICHG_MAX_UA);
	if (ua >= 500000)
		code = (ua - 400000) / 100000;

	return regmap_update_bits(chg->map, NCP1854_IBAT_SET,
				  NCP1854_ICHG_HIGH | NCP1854_ICHG, code);
}

static int ncp1854_get_ichg(struct ncp1854 *chg, int *ua)
{
	unsigned int val, code;
	int ret;

	ret = regmap_read(chg->map, NCP1854_IBAT_SET, &val);
	if (ret)
		return ret;

	code = FIELD_GET(NCP1854_ICHG, val);
	*ua = code ? 400000 + code * 100000 : NCP1854_ICHG_MIN_UA;
	if (val & NCP1854_ICHG_HIGH)
		*ua += 1600000;
	return 0;
}

/* End-of-charge current: 100 mA in steps of 25 mA */
static int ncp1854_set_ieoc(struct ncp1854 *chg, int ua)
{
	int code = clamp((ua - NCP1854_IEOC_MIN_UA) / NCP1854_IEOC_STEP_UA, 0, 7);

	return regmap_update_bits(chg->map, NCP1854_IBAT_SET, NCP1854_IEOC,
				  FIELD_PREP(NCP1854_IEOC, code));
}

static int ncp1854_get_ieoc(struct ncp1854 *chg, int *ua)
{
	unsigned int val;
	int ret;

	ret = regmap_read(chg->map, NCP1854_IBAT_SET, &val);
	if (ret)
		return ret;

	*ua = NCP1854_IEOC_MIN_UA + FIELD_GET(NCP1854_IEOC, val) * NCP1854_IEOC_STEP_UA;
	return 0;
}

/*
 * Input current limit: 100 mA or 500 mA in one field; a second field, when not zero, takes
 * over with 700 mA to 2 A in steps of 100 mA. Measured on the phone under the 3.18 kernel:
 * with the second field at zero the first one decides (the battery current rose from about
 * 100 mA to about 500 mA on changing it). The vendor driver's table puts 600 mA at zero.
 */
static int ncp1854_set_iin(struct ncp1854 *chg, int ua)
{
	int ret;

	if (ua < NCP1854_IIN_TA_MIN_UA + 100000) {
		ret = regmap_update_bits(chg->map, NCP1854_MISC_SET, NCP1854_IINLIM,
					 ua >= 500000 ? 1 : 0);
		if (ret)
			return ret;
		ret = regmap_update_bits(chg->map, NCP1854_IINLIM_SET, NCP1854_IINLIM_TA, 0);
	} else {
		ua = min(ua, NCP1854_IIN_TA_MAX_UA);
		ret = regmap_update_bits(chg->map, NCP1854_IINLIM_SET, NCP1854_IINLIM_TA,
					 FIELD_PREP(NCP1854_IINLIM_TA,
						    (ua - NCP1854_IIN_TA_MIN_UA) / 100000));
	}
	if (ret)
		return ret;

	return regmap_set_bits(chg->map, NCP1854_CTRL2, NCP1854_IINLIM_EN);
}

static int ncp1854_get_iin(struct ncp1854 *chg, int *ua)
{
	unsigned int misc, ta;
	int ret;

	ret = regmap_read(chg->map, NCP1854_MISC_SET, &misc);
	if (ret)
		return ret;
	ret = regmap_read(chg->map, NCP1854_IINLIM_SET, &ta);
	if (ret)
		return ret;

	ta = FIELD_GET(NCP1854_IINLIM_TA, ta);
	if (ta)
		*ua = NCP1854_IIN_TA_MIN_UA + ta * 100000;
	else
		*ua = FIELD_GET(NCP1854_IINLIM, misc) ? 500000 : 100000;
	return 0;
}

static int ncp1854_get_property(struct power_supply *psy, enum power_supply_property psp,
				union power_supply_propval *val)
{
	struct ncp1854 *chg = power_supply_get_drvdata(psy);
	unsigned int state;
	int ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
	case POWER_SUPPLY_PROP_ONLINE:
		ret = ncp1854_get_state(chg, &state);
		if (ret)
			return ret;
		break;
	default:
		break;
	}

	switch (psp) {
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = chg->health;
		return 0;
	case POWER_SUPPLY_PROP_STATUS:
		if (state == NCP1854_STATE_DONE || (state == NCP1854_STATE_CV && chg->full))
			val->intval = POWER_SUPPLY_STATUS_FULL;
		else if (state == NCP1854_STATE_STANDBY || state == NCP1854_STATE_HALTED)
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		else if (state >= NCP1854_STATE_SAFE && state <= NCP1854_STATE_WEAK_CHARGE)
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		else
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
		return 0;
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = state >= NCP1854_STATE_STANDBY && state <= NCP1854_STATE_HALTED;
		return 0;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		return ncp1854_get_vbat(chg, &val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		return ncp1854_get_ichg(chg, &val->intval);
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		return ncp1854_get_ieoc(chg, &val->intval);
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		return ncp1854_get_iin(chg, &val->intval);
	default:
		return -EINVAL;
	}
}

static int ncp1854_set_property(struct power_supply *psy, enum power_supply_property psp,
				const union power_supply_propval *val)
{
	struct ncp1854 *chg = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		return ncp1854_set_vbat(chg, val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		return ncp1854_set_ichg(chg, val->intval);
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		return ncp1854_set_iin(chg, val->intval);
	default:
		return -EINVAL;
	}
}

static int ncp1854_property_is_writeable(struct power_supply *psy,
					 enum power_supply_property psp)
{
	return psp == POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE ||
	       psp == POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT ||
	       psp == POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT;
}

static const enum power_supply_property ncp1854_properties[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
};

static const char * const ncp1854_state_names[] = {
	"off", "standby", "safe charge", "pre-charge", "constant current", "constant voltage",
	"done", "dynamic power path", "weak battery: wait", "weak battery: safe",
	"weak battery: charge", "halted",
};

/* the chip's state by name: the power-supply class has one word for all charging phases */
static ssize_t charge_state_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct ncp1854 *chg = power_supply_get_drvdata(dev_to_psy(dev));
	unsigned int state;
	int ret;

	ret = ncp1854_get_state(chg, &state);
	if (ret)
		return ret;

	return sysfs_emit(buf, "%s\n", state < ARRAY_SIZE(ncp1854_state_names) ?
			  ncp1854_state_names[state] : "boost");
}
static DEVICE_ATTR_RO(charge_state);

static struct attribute *ncp1854_attrs[] = {
	&dev_attr_charge_state.attr,
	NULL
};
ATTRIBUTE_GROUPS(ncp1854);

static const struct power_supply_desc ncp1854_desc = {
	.name = "ncp1854-charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = ncp1854_properties,
	.num_properties = ARRAY_SIZE(ncp1854_properties),
	.get_property = ncp1854_get_property,
	.set_property = ncp1854_set_property,
	.property_is_writeable = ncp1854_property_is_writeable,
};

/*
 * Pending interrupt flags keep the chip halted; it resumes once they have been read.
 * The phone starts with some set every time.
 */
static void ncp1854_read_flags(struct ncp1854 *chg)
{
	u8 flags[NCP1854_INT_COUNT];

	if (regmap_bulk_read(chg->map, NCP1854_INT_FIRST, flags, sizeof(flags)))
		return;

	if (flags[0] || flags[1] || flags[2])
		dev_info(chg->dev, "interrupt flags read and cleared: %02x %02x %02x\n",
			 flags[0], flags[1], flags[2]);
}

/*
 * Lithium cells must not be charged below freezing or when hot. Without a temperature the
 * chip's own limits are all there is, which is said once in the log.
 */
static void ncp1854_check_temp(struct ncp1854 *chg)
{
	struct power_supply *bat = power_supply_get_by_name(NCP1854_BATTERY);
	union power_supply_propval val;
	int health = POWER_SUPPLY_HEALTH_GOOD;
	int ret = -ENODEV;

	if (bat) {
		ret = power_supply_get_property(bat, POWER_SUPPLY_PROP_TEMP, &val);
		power_supply_put(bat);
	}
	if (ret) {
		if (!chg->no_temp_told)
			dev_warn(chg->dev, "no battery temperature: charging is not guarded by it\n");
		chg->no_temp_told = true;
	} else if (val.intval > chg->temp_max ||
		   (chg->health == POWER_SUPPLY_HEALTH_OVERHEAT &&
		    val.intval > chg->temp_max - NCP1854_TEMP_HYST)) {
		health = POWER_SUPPLY_HEALTH_OVERHEAT;
	} else if (val.intval < chg->temp_min ||
		   (chg->health == POWER_SUPPLY_HEALTH_COLD &&
		    val.intval < chg->temp_min + NCP1854_TEMP_HYST)) {
		health = POWER_SUPPLY_HEALTH_COLD;
	}

	if (health == chg->health)
		return;

	dev_warn(chg->dev, "battery at %d.%d C: charging %s\n", val.intval / 10,
		 abs(val.intval) % 10,
		 health == POWER_SUPPLY_HEALTH_GOOD ? "resumed" : "stopped");
	regmap_update_bits(chg->map, NCP1854_CTRL1, NCP1854_CHG_EN,
			   health == POWER_SUPPLY_HEALTH_GOOD ? NCP1854_CHG_EN : 0);
	chg->health = health;
	power_supply_changed(chg->psy);
}

/*
 * A lithium cell is harmed by running flat. With no cable to charge it, the box is switched
 * off in an orderly way once the battery has stayed under its lowest allowed voltage.
 */
static void ncp1854_check_voltage(struct ncp1854 *chg)
{
	struct power_supply *bat = power_supply_get_by_name(NCP1854_BATTERY);
	union power_supply_propval val;
	int ret = -ENODEV;

	if (bat) {
		ret = power_supply_get_property(bat, POWER_SUPPLY_PROP_VOLTAGE_NOW, &val);
		power_supply_put(bat);
	}
	if (ret || val.intval >= chg->volt_min || chg->state != NCP1854_STATE_OFF) {
		chg->low_polls = 0;
		return;
	}
	/* once, at the third low reading in a row */
	if (++chg->low_polls != NCP1854_LOW_POLLS)
		return;
	dev_crit(chg->dev, "battery at %d mV and no cable: switching off\n", val.intval / 1000);
	orderly_poweroff(true);
}

/*
 * The chip ends a charge when the current through its measuring resistor falls under the
 * end-of-charge level. The phone is fed through that resistor too and may by itself draw more
 * than that: "done" then never comes. Where the battery driver reads the battery's own current,
 * that settles it: full once the chip holds the target voltage and the battery takes less.
 * The battery's voltage is asked too: with the phone taking much (its screen lit), the battery
 * gets little long before it is full, and the chip still names its phase "constant voltage".
 */
static void ncp1854_check_full(struct ncp1854 *chg)
{
	struct power_supply *bat;
	union power_supply_propval val = { 0 }, volt = { 0 };
	bool full = chg->full;
	int ret = -ENODEV;
	int ieoc, vbat;

	if (chg->state != NCP1854_STATE_CV) {
		chg->full_polls = 0;
		full = false;
	} else if (!full) {
		bat = power_supply_get_by_name(NCP1854_BATTERY);
		if (bat) {
			ret = power_supply_get_property(bat, POWER_SUPPLY_PROP_CURRENT_NOW, &val) ?:
			      power_supply_get_property(bat, POWER_SUPPLY_PROP_VOLTAGE_NOW, &volt);
			power_supply_put(bat);
		}
		if (ret || ncp1854_get_ieoc(chg, &ieoc) || ncp1854_get_vbat(chg, &vbat) ||
		    val.intval >= ieoc || volt.intval < vbat - NCP1854_VBAT_STEP_UV)
			chg->full_polls = 0;
		else if (++chg->full_polls == NCP1854_FULL_POLLS)
			full = true;
	}

	if (full == chg->full)
		return;
	if (full)
		dev_info(chg->dev, "the battery takes %d mA at %d mV: full\n",
			 val.intval / 1000, volt.intval / 1000);
	chg->full = full;
	power_supply_changed(chg->psy);
}

static int ncp1854_hw_init(struct ncp1854 *chg)
{
	struct power_supply_battery_info *bat;
	u32 iin = 500000;
	int ret;

	/* the vendor driver's settings: limits by I2C, no charge time-out, automatic input limit */
	ret = regmap_update_bits(chg->map, NCP1854_CTRL2,
				 NCP1854_TRANS_EN | NCP1854_IINSET_PIN_EN |
				 NCP1854_CHGTO_DIS | NCP1854_AICL_EN,
				 NCP1854_CHGTO_DIS | NCP1854_AICL_EN);
	if (ret)
		return ret;
	ret = regmap_update_bits(chg->map, NCP1854_CTRL1,
				 NCP1854_TJ_WARN_OPT | NCP1854_INT_MASK, NCP1854_INT_MASK);
	if (ret)
		return ret;
	/* weak-battery current 300 mA, system switch-over at 3.4 V */
	ret = regmap_update_bits(chg->map, NCP1854_MISC_SET,
				 NCP1854_IWEAK | NCP1854_CTRL_VFET,
				 FIELD_PREP(NCP1854_IWEAK, 3) | FIELD_PREP(NCP1854_CTRL_VFET, 3));
	if (ret)
		return ret;

	/* without a battery description the limits stay as the bootloader left them */
	if (!power_supply_get_battery_info(chg->psy, &bat)) {
		if (bat->constant_charge_voltage_max_uv > 0)
			ret = ncp1854_set_vbat(chg, bat->constant_charge_voltage_max_uv);
		if (!ret && bat->constant_charge_current_max_ua > 0)
			ret = ncp1854_set_ichg(chg, bat->constant_charge_current_max_ua);
		if (!ret && bat->charge_term_current_ua > 0)
			ret = ncp1854_set_ieoc(chg, bat->charge_term_current_ua);
		/* "operating-range-celsius" of the battery description */
		if (bat->temp_min != INT_MIN)
			chg->temp_min = bat->temp_min * 10;
		if (bat->temp_max != INT_MAX)
			chg->temp_max = bat->temp_max * 10;
		/* "voltage-min-design-microvolt" */
		if (bat->voltage_min_design_uv > 0)
			chg->volt_min = bat->voltage_min_design_uv;
		power_supply_put_battery_info(chg->psy, bat);
		if (ret)
			return ret;
	}

	device_property_read_u32(chg->dev, "input-current-limit-microamp", &iin);
	ret = ncp1854_set_iin(chg, iin);
	if (ret)
		return ret;

	ncp1854_read_flags(chg);

	/* not against the temperature guard, when the settings are written again */
	return regmap_update_bits(chg->map, NCP1854_CTRL1, NCP1854_CHG_EN,
				  chg->health == POWER_SUPPLY_HEALTH_GOOD ? NCP1854_CHG_EN : 0);
}

/*
 * The chip forgets its settings the moment the cable goes, however briefly: seen on the phone,
 * it then holds the battery at 3.6 V from 100 mA of input and names that "done". One bit that
 * only the set-up writes tells it; with the cable back, everything is written again.
 */
static void ncp1854_check_setup(struct ncp1854 *chg, unsigned int state)
{
	unsigned int val;

	if (state == NCP1854_STATE_OFF || regmap_read(chg->map, NCP1854_CTRL2, &val) ||
	    (val & NCP1854_CHGTO_DIS))
		return;

	if (ncp1854_hw_init(chg))
		dev_err(chg->dev, "the settings were lost with the cable and cannot be written again\n");
	else
		dev_info(chg->dev, "the settings were lost with the cable: written again\n");
}

/* The regular read also keeps the chip's own watchdog from switching charging off */
static void ncp1854_poll(struct work_struct *work)
{
	struct ncp1854 *chg = container_of(work, struct ncp1854, poll.work);
	unsigned int state;

	ncp1854_check_temp(chg);

	if (!ncp1854_get_state(chg, &state)) {
		if (state == NCP1854_STATE_HALTED)
			ncp1854_read_flags(chg);
		ncp1854_check_setup(chg, state);
		if (state != chg->state) {
			dev_info(chg->dev, "state %u -> %u\n", chg->state, state);
			chg->state = state;
			power_supply_changed(chg->psy);
		}
		ncp1854_check_voltage(chg);
		ncp1854_check_full(chg);
	}

	schedule_delayed_work(&chg->poll, NCP1854_POLL);
}

static int ncp1854_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config cfg = {};
	struct ncp1854 *chg;
	int vbat, ichg, iin, ret;

	chg = devm_kzalloc(dev, sizeof(*chg), GFP_KERNEL);
	if (!chg)
		return -ENOMEM;

	chg->dev = dev;
	chg->temp_min = NCP1854_TEMP_MIN;
	chg->temp_max = NCP1854_TEMP_MAX;
	chg->volt_min = NCP1854_VOLT_MIN_UV;
	chg->health = POWER_SUPPLY_HEALTH_GOOD;
	chg->map = devm_regmap_init_i2c(client, &ncp1854_regmap);
	if (IS_ERR(chg->map))
		return PTR_ERR(chg->map);

	ret = ncp1854_get_state(chg, &chg->state);
	if (ret)
		return dev_err_probe(dev, ret, "no answer from the charger\n");

	cfg.drv_data = chg;
	cfg.fwnode = dev_fwnode(dev);
	cfg.attr_grp = ncp1854_groups;
	chg->psy = devm_power_supply_register(dev, &ncp1854_desc, &cfg);
	if (IS_ERR(chg->psy))
		return PTR_ERR(chg->psy);

	ret = ncp1854_hw_init(chg);
	if (ret)
		return dev_err_probe(dev, ret, "cannot set the charger up\n");

	ret = devm_delayed_work_autocancel(dev, &chg->poll, ncp1854_poll);
	if (ret)
		return ret;
	/* the first look comes early: the state read above predates the set-up */
	schedule_delayed_work(&chg->poll, HZ);

	if (!ncp1854_get_vbat(chg, &vbat) && !ncp1854_get_ichg(chg, &ichg) &&
	    !ncp1854_get_iin(chg, &iin))
		dev_info(dev, "state %u, charge to %d mV at %d mA, input limit %d mA\n",
			 chg->state, vbat / 1000, ichg / 1000, iin / 1000);

	return 0;
}

static const struct of_device_id ncp1854_of_match[] = {
	{ .compatible = "onnn,ncp1854" },
	{ }
};
MODULE_DEVICE_TABLE(of, ncp1854_of_match);

static struct i2c_driver ncp1854_driver = {
	.driver = {
		.name = "ncp1854-charger",
		.of_match_table = ncp1854_of_match,
	},
	.probe = ncp1854_probe,
};
module_i2c_driver(ncp1854_driver);

MODULE_DESCRIPTION("onsemi NCP1854 battery charger driver");
MODULE_LICENSE("GPL");
