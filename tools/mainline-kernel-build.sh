#!/bin/sh
# Builds this project's own 7.0 kernel in the container: the mt6735-mainline tree with the
# Nura configuration plus the drivers from kernel-drivers/ and the Wi-Fi stack from kernel-wifi/
# (which needs src/bpi-mt6625, see kernel-wifi/README.md). Result: backup/mainline/vmlinuz-own
# The tree lives inside the container (~/kbuild/linux): macOS folders cannot hold a kernel tree,
# which has file names differing only in case.
# Usage: mainline-kernel-build.sh [make target, default Image.gz]
cd "$(dirname "$0")/.." || exit 1
docker exec homemini-pmb sh -c '
set -e
cd ~/kbuild/linux
P=/work/kernel-drivers
python3 $P/apply.py .
python3 /work/kernel-wifi/apply.py . /work/src/bpi-mt6625
# g_cdc would hold the USB port, and the early-boot scripts could not set up their own network
# built in, not as modules: no modules of this kernel are installed on the phone. Without the
# event interface the power button has no device file and its handler cannot start.
scripts/config -e CHARGER_NCP1854 -e BATTERY_MT6328 -e POWER_RESET -e POWER_RESET_MT6328 -e INPUT_EVDEV -d USB_CDC_COMPOSITE
# the chip temperature sensors and the fuse block holding their calibration
scripts/config -e MTK_SOC_THERMAL -e NVMEM_MTK_EFUSE
# the clock chip, built in so that the time is right from the first second (docs/GUIDE.md, 7.13)
scripts/config -e RTC_DRV_MT6397
# the firewall: nftables built in, with IPv6 built in too, without which the mixed table does not exist
scripts/config -e IPV6 -e NF_CONNTRACK -e NF_TABLES -e NF_TABLES_INET -e NFT_CT -e NFT_REJECT -e NFT_REJECT_INET -e NFT_LIMIT -e NFT_LOG -e NF_NAT -e NFT_NAT -e NFT_MASQ
# the light of the screen as a system device, so that it can be switched off
scripts/config -e PWM_MTK_DISP -e BACKLIGHT_PWM
# the sleep of the screen, as a system device like the light
scripts/config -e LCD_CLASS_DEVICE -e LCD_MT6735_SLEEP
# the two volume buttons, on the keypad block of the processor
scripts/config -e KEYBOARD_MT6779
# the touch screen: the Himax chip has a driver in the kernel
scripts/config -e TOUCHSCREEN_HIMAX_HX852X
# the speed of the processor in three steps; the governor of the kernel decides
scripts/config -e ARM_MT6735_CPUFREQ
# not built: the chip-name driver does not know this chip, and the display driver has no panel
# driver to work with (the screen shows the picture the bootloader left)
scripts/config -d MTK_SOCINFO -d DRM_MEDIATEK
# Wi-Fi: the vendor stack for the MT6625L radio, and the Wi-Fi core of the kernel built in too
scripts/config -e CFG80211 -e NL80211_TESTMODE -e MTK_COMBO -e MTK_BTIF -e MTK_COMBO_CHIP_CONSYS_6735 -e MTK_COMBO_COMM -e MTK_COMBO_WIFI --set-str MTK_PLATFORM mt6735
make ARCH=arm64 LLVM=1 olddefconfig > /dev/null
grep -q "^CONFIG_ARM_MT6735_CPUFREQ=y" .config && grep -q "^CONFIG_CHARGER_NCP1854=y" .config && grep -q "^CONFIG_LCD_MT6735_SLEEP=y" .config && grep -q "^CONFIG_BATTERY_MT6328=y" .config && grep -q "^CONFIG_POWER_RESET_MT6328=y" .config && grep -q "^CONFIG_INPUT_EVDEV=y" .config && grep -q "^CONFIG_MTK_COMBO_WIFI=y" .config && grep -q "^CONFIG_MTK_SOC_THERMAL=y" .config && grep -q "^CONFIG_NVMEM_MTK_EFUSE=y" .config && grep -q "^CONFIG_NF_TABLES_INET=y" .config && grep -q "^CONFIG_NFT_CT=y" .config && grep -q "^CONFIG_PWM_MTK_DISP=y" .config && grep -q "^CONFIG_BACKLIGHT_PWM=y" .config && grep -q "^CONFIG_KEYBOARD_MT6779=y" .config && grep -q "^CONFIG_TOUCHSCREEN_HIMAX_HX852X=y" .config || { echo "the drivers did not make it into the configuration"; exit 1; }
target="${1:-Image.gz}"
make ARCH=arm64 LLVM=1 KALLSYMS_EXTRA_PASS=1 -j8 "$target" > ~/kbuild/build.log 2>&1 || { grep -E "error|Error" ~/kbuild/build.log | head -20; exit 1; }
tail -2 ~/kbuild/build.log
# the list of what is built in: installed on the phone, it tells the module loader what needs no loading
mkdir -p /work/backup/mainline/modules-own && cp modules.builtin modules.builtin.modinfo /work/backup/mainline/modules-own/
if [ "$target" = Image.gz ]; then cp arch/arm64/boot/Image.gz /work/backup/mainline/vmlinuz-own; ls -la /work/backup/mainline/vmlinuz-own; fi
' _ "$1"
