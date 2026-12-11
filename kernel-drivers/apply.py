#!/usr/bin/env python3
"""Puts this folder's drivers into a kernel tree: copies the sources and makes the few edits
to existing files. Safe to run again. Usage: apply.py KERNEL-TREE"""
import os
import shutil
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
tree = sys.argv[1]
sup = os.path.join(tree, "drivers/power/supply")

for f in ("ncp1854_charger.c", "mt6328_battery.c"):
    shutil.copy(os.path.join(here, f), sup)
shutil.copy(os.path.join(here, "mt6328_poweroff.c"), os.path.join(tree, "drivers/power/reset"))


def edit(path, marker, change):
    p = os.path.join(tree, path)
    s = open(p).read()
    if marker not in s:
        s2 = change(s)
        assert s2 != s, "nothing changed in " + path
        open(p, "w").write(s2)


def before_last_endif(entry):
    def change(s):
        i = s.rindex("\nendif")
        return s[:i + 1] + entry + s[i + 1:]
    return change


kconfig = open(os.path.join(here, "Kconfig.add")).read()
edit("drivers/power/supply/Kconfig", "CHARGER_NCP1854", before_last_endif(kconfig))
edit("drivers/power/supply/Kconfig", "BATTERY_MT6328", before_last_endif(kconfig))
edit("drivers/power/supply/Makefile", "ncp1854_charger",
     lambda s: s + "obj-$(CONFIG_CHARGER_NCP1854)\t+= ncp1854_charger.o\n")
edit("drivers/power/supply/Makefile", "mt6328_battery",
     lambda s: s + "obj-$(CONFIG_BATTERY_MT6328)\t+= mt6328_battery.o\n")
reset = open(os.path.join(here, "Kconfig.reset.add")).read()
edit("drivers/power/reset/Kconfig", "POWER_RESET_MT6328", before_last_endif(reset))
edit("drivers/power/reset/Makefile", "mt6328_poweroff",
     lambda s: s + "obj-$(CONFIG_POWER_RESET_MT6328)\t+= mt6328_poweroff.o\n")
# the power-management chip's core driver creates its sub-devices from a fixed list
edit("drivers/mfd/mt6397-core.c", "mt6328-battery",
     lambda s: s.replace('''		.of_compatible = "mediatek,mt6328-keys"
	},
};''', '''		.of_compatible = "mediatek,mt6328-keys"
	}, {
		.name = "mt6328-battery",
	},
};'''))
edit("drivers/mfd/mt6397-core.c", "mt6328-poweroff",
     lambda s: s.replace('''		.name = "mt6328-battery",
	},
};''', '''		.name = "mt6328-battery",
	}, {
		.name = "mt6328-poweroff",
	},
};'''))
# the clock chip inside the power chip: MT6323's registers, at this chip's address (3.18: RTC_BASE)
edit("drivers/mfd/mt6397-core.c", "mt6328_rtc_resources",
     lambda s: s.replace('''static const struct mfd_cell mt6328_devs[] = {''',
                         '''static const struct resource mt6328_rtc_resources[] = {
	DEFINE_RES_MEM(0x4000, 0x40),
	DEFINE_RES_IRQ(MT6328_IRQ_STATUS_RTC),
};

static const struct mfd_cell mt6328_devs[] = {''').replace('''		.name = "mt6328-poweroff",
	},
};''', '''		.name = "mt6328-poweroff",
	}, {
		.name = "mt6397-rtc",
		.num_resources = ARRAY_SIZE(mt6328_rtc_resources),
		.resources = mt6328_rtc_resources,
		.of_compatible = "mediatek,mt6328-rtc",
	},
};'''))
# the power chip's link: the bootloader and 3.18 both leave watchdog source 10 off (0xfffffbff);
# with it on, the link's watchdog fires once at every start
edit("drivers/soc/mediatek/mtk-pmic-wrap.c", "0xfffffbff",
     lambda s: s.replace('''	.int_en_all = GENMASK(31, 0),
	.spi_w = PWRAP_MAN_CMD_SPI_WRITE,
	.wdt_src = PWRAP_WDT_SRC_MASK_ALL,
	.caps = PWRAP_CAP_RESET | PWRAP_CAP_DCM,
	.init_reg_clock = pwrap_common_init_reg_clock,
	.init_soc_specific = NULL,
};

static const struct pmic_wrapper_type pwrap_mt6735m = {''', '''	.int_en_all = GENMASK(31, 0),
	.spi_w = PWRAP_MAN_CMD_SPI_WRITE,
	.wdt_src = 0xfffffbff,
	.caps = PWRAP_CAP_RESET | PWRAP_CAP_DCM,
	.init_reg_clock = pwrap_common_init_reg_clock,
	.init_soc_specific = NULL,
};

static const struct pmic_wrapper_type pwrap_mt6735m = {'''))
# the other processor cores: arm64 picks a core's start method from a fixed list
shutil.copy(os.path.join(here, "mt6735_smp.c"), os.path.join(tree, "arch/arm64/kernel"))
edit("arch/arm64/kernel/Makefile", "mt6735_smp", lambda s: s + "obj-y\t\t\t\t\t+= mt6735_smp.o\n")
edit("arch/arm64/kernel/cpu_ops.c", "mt6735_smp_ops",
     lambda s: s.replace("""extern const struct cpu_operations cpu_psci_ops;
""", """extern const struct cpu_operations cpu_psci_ops;
extern const struct cpu_operations mt6735_smp_ops;
""").replace("""	&smp_spin_table_ops,
	&cpu_psci_ops,
	NULL,""", """	&smp_spin_table_ops,
	&cpu_psci_ops,
	&mt6735_smp_ops,
	NULL,"""))
# the screen's sleep: listed among the panel switches
shutil.copy(os.path.join(here, "mt6735_screen.c"), os.path.join(tree, "drivers/video/backlight"))
lcd = open(os.path.join(here, "Kconfig.lcd.add")).read()
edit("drivers/video/backlight/Kconfig", "LCD_MT6735_SLEEP",
     lambda s: s.replace("if LCD_CLASS_DEVICE\n\n", "if LCD_CLASS_DEVICE\n\n" + lcd, 1))
edit("drivers/video/backlight/Makefile", "mt6735_screen",
     lambda s: s + "obj-$(CONFIG_LCD_MT6735_SLEEP)\t\t+= mt6735_screen.o\n")
# the chip's temperature sensors: this chip's table for the kernel's own MediaTek sensor driver
if "mt6735_thermal_data" not in open(os.path.join(tree, "drivers/thermal/mediatek/auxadc_thermal.c")).read():
    subprocess.run(["patch", "-s", "-p1", "-d", tree, "-i",
                    os.path.join(here, "auxadc-thermal-mt6735.patch")], check=True)
# the clock chip: the kernel's driver reads the year register from 1900, the phone's own software
# (bootloader, 3.18) counts it from 1968; a known fault upstream, its posted fix is not merged
if "RTC_YEAR_1968" not in open(os.path.join(tree, "drivers/rtc/rtc-mt6397.c")).read():
    subprocess.run(["patch", "-s", "-p1", "-d", tree, "-i",
                    os.path.join(here, "rtc-mt6397-year-1968.patch")], check=True)
# the hardware watchdog: the bootloader leaves it running in two stages (a warning interrupt, then
# the reset), and the driver took it over without setting its own mode (docs/GUIDE.md, rule 16)
edit("drivers/watchdog/mtk_wdt.c", "mtk_wdt_start(wdt_dev);\n\t}\n}",
     lambda s: s.replace("""static void mtk_wdt_init(struct watchdog_device *wdt_dev)
{""", """static int mtk_wdt_start(struct watchdog_device *wdt_dev);

static void mtk_wdt_init(struct watchdog_device *wdt_dev)
{""").replace("""		set_bit(WDOG_HW_RUNNING, &wdt_dev->status);
		mtk_wdt_set_timeout(wdt_dev, wdt_dev->timeout);""", """		set_bit(WDOG_HW_RUNNING, &wdt_dev->status);
		mtk_wdt_start(wdt_dev);"""))
# the power chip's interrupts: the list counts them without gaps, the chip's registers have gaps
# (3.18: upmu_hw.h); the clock's is bit 9, and with number 8 its interrupt never arrived
edit("include/linux/mfd/mt6328/core.h", "MT6328_IRQ_STATUS_RTC = 9",
     lambda s: s.replace("MT6328_IRQ_STATUS_RTC,", "MT6328_IRQ_STATUS_RTC = 9,")
                .replace("MT6328_IRQ_STATUS_ACCDET,", "MT6328_IRQ_STATUS_ACCDET = 12,")
                .replace("MT6328_IRQ_STATUS_VCORE_OC,", "MT6328_IRQ_STATUS_VCORE_OC = 21,")
                .replace("MT6328_IRQ_STATUS_VPA_OC,", "MT6328_IRQ_STATUS_VPA_OC = 24,"))
# the power chip's regulator table: the processor supply's voltage was read from the amplifier supply's register
edit("drivers/regulator/mt6328-regulator.c", "MT6328_VPROC_CON9, MT6328_VPROC_CON11, 0x7f",
     lambda s: s.replace("MT6328_VPROC_CON9, MT6328_VPA_CON11, 0x7f", "MT6328_VPROC_CON9, MT6328_VPROC_CON11, 0x7f"))
# and the memory supply's on-bit from another block's register (3.18: RG_VSRAM_EN in LDO_VSRAM_CON0)
edit("drivers/regulator/mt6328-regulator.c", "ldo_volt_range1, MT6328_LDO_VSRAM_CON0, 1,",
     lambda s: s.replace("ldo_volt_range1, MT6328_VSRAM_CON9, 1,", "ldo_volt_range1, MT6328_LDO_VSRAM_CON0, 1,"))
# the processor's speed in three steps (7.0 has a speed driver for sister chips, not for this one)
shutil.copy(os.path.join(here, "mt6735_cpufreq.c"), os.path.join(tree, "drivers/cpufreq"))
speed = open(os.path.join(here, "Kconfig.cpufreq.add")).read()
edit("drivers/cpufreq/Kconfig.arm", "ARM_MT6735_CPUFREQ",
     lambda s: s.replace("config ARM_MEDIATEK_CPUFREQ\n", speed + "config ARM_MEDIATEK_CPUFREQ\n", 1))
edit("drivers/cpufreq/Makefile", "mt6735_cpufreq",
     lambda s: s + "obj-$(CONFIG_ARM_MT6735_CPUFREQ)\t+= mt6735_cpufreq.o\n")
print("drivers in place")
