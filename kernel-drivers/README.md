# Kernel drivers for the ASUS ZenFone 3 Max (ZC520TL) on a modern kernel

Five drivers and a core start method written for this phone on Linux 7.0 (tree: `gitlab.com/mt6735-mainline/linux`, branch `mt6735-stable-7.0.y`). None of this was covered in that tree.

| File | What it drives | Where it shows up |
|---|---|---|
| `ncp1854_charger.c` | onsemi NCP1854 switching battery charger, on I2C | `/sys/class/power_supply/ncp1854-charger/` |
| `mt6328_battery.c` | battery voltage and temperature through the measuring converter of the MediaTek MT6328 power-management chip, and the battery's current through its gauge | `/sys/class/power_supply/mt6328-battery/` |
| `mt6328_poweroff.c` | switching the phone off through the MT6328 | `poweroff` cuts the power |
| `mt6735_smp.c` | starting processor cores 1 to 3 of the MT6735/MT6737, and switching them off again | four cores instead of one; `/sys/devices/system/cpu/cpu*/online` |
| `mt6735_screen.c` | sleep and wake of the screen the bootloader left running on the MT6735/MT6737 | `/sys/class/lcd/mt6735-screen/lcd_power` (4 asleep, 0 awake) |
| `mt6735_cpufreq.c` | the speed of the MT6735/MT6737 cores in three steps of the clock's divider, each with its voltage of the cores' supply and of their memory's | `/sys/devices/system/cpu/cpu0/cpufreq/`: 819000, 409500, 204750 kHz |
| `auxadc-thermal-mt6735.patch` | the chip's three temperature sensors, as an addition to the kernel's own `auxadc_thermal.c` | `/sys/class/thermal/`: `soc-thermal` (the hottest), `cpu-thermal`, `gpu-thermal`, `modem-thermal` |
| `rtc-mt6397-year-1968.patch` | the clock chip's year, which the phone's software keeps as a count from 1968, as a fix to the kernel's own `rtc-mt6397` | the date is right, not 60 years ahead |
| `Kconfig.add`, `Kconfig.reset.add`, `Kconfig.lcd.add`, `Kconfig.cpufreq.add` | the configuration entries | added to `drivers/power/supply/Kconfig`, `drivers/power/reset/Kconfig`, `drivers/video/backlight/Kconfig` and `drivers/cpufreq/Kconfig.arm` |
| `apply.py` | copies the sources into a kernel tree and makes the edits to existing files; safe to run again | — |

## Use

```bash
python3 kernel-drivers/apply.py /path/to/linux
```

Then `CONFIG_CHARGER_NCP1854=y`, `CONFIG_BATTERY_MT6328=y`, `CONFIG_POWER_RESET_MT6328=y`, `CONFIG_LCD_CLASS_DEVICE=y`, `CONFIG_LCD_MT6735_SLEEP=y` and `CONFIG_ARM_MT6735_CPUFREQ=y` are set. In this repository `tools/mainline-kernel-build.sh` does all of it; see section 7 of `docs/GUIDE.md`.

Besides the `Kconfig` entries and `Makefile` lines, `apply.py` adds three entries — `mt6328-battery`, `mt6328-poweroff` and the clock chip — to the sub-device list of the MT6328 in `drivers/mfd/mt6397-core.c`: that core driver creates its sub-devices from a fixed list. It also gives the MT6328's interrupt list the chip's real numbers (`include/linux/mfd/mt6328/core.h`), keeps one watchdog source of the link to that chip off (`drivers/soc/mediatek/mtk-pmic-wrap.c`), makes the hardware watchdog's driver set its own mode (`drivers/watchdog/mtk_wdt.c`), and corrects two registers in the MT6328's regulator table (`drivers/regulator/mt6328-regulator.c`: the processor supply's voltage, the memory supply's on-bit); the reasons are in `docs/GUIDE.md`, 7.5, 7.12, 7.13 and 7.14.

`mt6735_smp.c` is not a driver but a start method for processor cores 1 to 3 (`enable-method = "mediatek,mt6735-smp"`): the firmware's `CPU_ON` leaves switching a core's power on to the kernel, and this does both. `apply.py` puts it into `arch/arm64/kernel/` and adds it to the fixed list of start methods in `cpu_ops.c`.

## Device tree

The charger is described as an I2C device; the battery driver needs no node.

```dts
battery: battery {
	compatible = "simple-battery";
	constant-charge-current-max-microamp = <1000000>;
	constant-charge-voltage-max-microvolt = <4100000>;
	charge-term-current-microamp = <200000>;
	operating-range-celsius = <0 45>;
};

&i2c1 {
	charger@36 {
		compatible = "onnn,ncp1854";
		reg = <0x36>;
		monitored-battery = <&battery>;
		input-current-limit-microamp = <1000000>;
	};
};
```

Three regulators of the MT6328 must stay on, or the kernel switches them off 30 seconds after start: `vaux18`, the measuring converter's supply (the voltage then reads as full scale), `vaud28`, the gauge's supply (the current then cannot be read), and on this phone `vusb33`.

The screen's sleep needs a node with the link's and its clock generator's registers and a reference to the picture path's clock switches:

```dts
screen-sleep@14011000 {
	compatible = "mediatek,mt6735-screen-sleep";
	reg = <0 0x14011000 0 0x1000>, <0 0x14017000 0 0x1000>;
	mediatek,mmsys = <&mmsys>;
};
```

## What they do

Charger: sets the charge voltage, charge current, end-of-charge current and input current limit from the device tree; switches charging on; reads the chip every ten seconds; writes the settings again when the chip has lost them with the cable; stops charging while the battery is outside `operating-range-celsius` and resumes 3 °C inside it. Voltage, current and input limit can be changed at run time through the power-supply files.

The charger's `status` becomes `Full` either at the chip's own "done" or, where the battery driver gives the battery's current, when the chip holds the target voltage and the battery takes less than `charge_term_current` at that voltage for three readings: the phone is fed through the chip's measuring resistor and can keep the chip from ever saying "done".

Battery: `voltage_now` in microvolts, `temp` in tenths of a degree Celsius, `current_now` in microamperes (positive into the battery).

Screen: for a phone whose picture is the bootloader's, with no display driver in use. Asleep: the stream stopped, the panel sent to sleep with the standard commands, the link's clock generator and the picture path's clocks off. Waking runs the steps backwards and gives every register its value back.

Speed: three steps, 819 MHz at 1.10 V, 409.5 MHz at 1.00 V and 204.75 MHz at 0.95 V, by the divider of the processor's clock; the 819 MHz are the bootloader's and are not retuned. The voltages are those of MediaTek's vendor table for the 1.45 GHz grade of the chip. The memory supply of the cores is moved with them, 16 register steps above. Up: the memory's supply, the cores' supply, then the speed; down: the speed first; the supplies one step of the table at a time. The kernel's governor chooses the step. In the device tree the first core names both supplies (`proc-supply`, `sram-supply`), and the cores' supply is allowed from 0.95 to 1.10 V. It needs the two corrections `apply.py` makes to the MT6328's regulator table.

Power-off: clears the power-hold bit in the chip's clock block. With a charger plugged in the chip starts the phone again at once.

## Limits

- Written from MediaTek's 3.18 vendor drivers for the same chips and from measurements on one phone; of the chips' datasheets only that of the charger's sister chip, NCP1855, was read. Charger state numbers that were never seen on the phone are marked as such in the source.
- The thermistor table and its pull-up resistor in `mt6328_battery.c` are those of this phone's battery, from its stock device tree. Another phone needs its own.
- The charger driver finds the temperature by the battery driver's name, `mt6328-battery`. Without it, it charges unguarded and says so once in the kernel log.
- No battery percentage, no reverse (USB host) mode of the charger. The gauge's scale carries this board's resistor (10 mΩ) and the vendor's correction (77 %); it was not checked against a meter.
- The screen's sleep closes the picture path's clock switches directly, behind the clock framework: the picture's own driver (`simpledrm`) holds them open there. The clocks' source (`VENCPLL`) stays on, so that the switches always answer.
- The screen's light is not this driver's, but it takes a change only while the picture runs: the driver lets the picture run 0.1 s longer before stopping it, so that a "light off" ordered just before still lands, and leaves the light's two clock switches open.
- The speed driver takes the bootloader's 819 MHz as given and does not check it; a chip of another grade, or a bootloader that leaves another speed, needs other voltages. The memory supply's values are in the kernel's regulator scale, which may be 100 mV off (the vendor's code counts from 600 mV, the kernel's table from 700 mV); they give the register values that were measured on the phone.
- Not submitted upstream; no device-tree binding documents.

Licence: GPL-2.0, as the kernel.
