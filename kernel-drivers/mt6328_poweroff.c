// SPDX-License-Identifier: GPL-2.0
/*
 * Power-off through the MediaTek MT6328 power-management chip.
 *
 * The chip keeps the phone on while a bit in its clock block is set; clearing it cuts the power.
 * Addresses and the value written follow MediaTek's 3.18 vendor code (rtc_bbpu_pwrdown() in
 * drivers/misc/mediatek/rtc/).
 * With a charger plugged in the chip keeps the power on; the phone is then restarted, as
 * MediaTek's mt_power_off() does.
 */

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/reboot.h>
#include <linux/regmap.h>

#define MT6328_RTC_BBPU			0x4000
#define  MT6328_RTC_BBPU_PWREN		BIT(0)
#define  MT6328_RTC_BBPU_AUTO		BIT(3)
#define  MT6328_RTC_BBPU_KEY		(0x43 << 8)
#define MT6328_RTC_WRTGR		0x403c

static int mt6328_poweroff(struct sys_off_data *data)
{
	struct regmap *map = data->cb_data;

	/* the power-hold bit (bit 2) is written as zero */
	regmap_write(map, MT6328_RTC_BBPU,
		     MT6328_RTC_BBPU_KEY | MT6328_RTC_BBPU_AUTO | MT6328_RTC_BBPU_PWREN);
	/* no sleeping here: the link to the chip sleeps if asked while it is still busy */
	mdelay(1);
	regmap_write(map, MT6328_RTC_WRTGR, 1);

	/* the power goes away within this time, unless a charger holds it */
	mdelay(1000);
	pr_emerg("a charger holds the power on: restarting instead\n");
	do_kernel_restart(NULL);

	return NOTIFY_DONE;
}

static int mt6328_poweroff_probe(struct platform_device *pdev)
{
	struct mt6397_chip *pmic = dev_get_drvdata(pdev->dev.parent);

	return devm_register_sys_off_handler(&pdev->dev, SYS_OFF_MODE_POWER_OFF,
					     SYS_OFF_PRIO_DEFAULT, mt6328_poweroff,
					     pmic->regmap);
}

static struct platform_driver mt6328_poweroff_driver = {
	.driver = {
		.name = "mt6328-poweroff",
	},
	.probe = mt6328_poweroff_probe,
};
module_platform_driver(mt6328_poweroff_driver);

MODULE_ALIAS("platform:mt6328-poweroff");
MODULE_DESCRIPTION("MediaTek MT6328 power-off driver");
MODULE_LICENSE("GPL");
