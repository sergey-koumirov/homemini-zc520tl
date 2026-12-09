# Wi-Fi for the 7.0 kernel

The phone's Wi-Fi is the MT6625L radio next to the MT6737T processor. No mainline driver exists
for it. This folder carries MediaTek's own driver stack onto kernel 7.0 for this phone.

- The stack itself is not stored here. It is taken from frank-w's Banana Pi tree, where it was
  carried forward to kernel 6.0 for the MT7623 chip:
  `git clone --depth 1 -b 6.0-mt6625 https://github.com/frank-w/BPI-Router-Linux.git src/bpi-mt6625`
  (commit `7a062657c7c0` at the time of writing).
- `stack-7.0.patch` holds the changes on top of it: the interfaces that changed between kernel
  6.0 and 7.0, the glue for the MT6735/MT6737 chip (made from the MT7623 glue and the 3.18
  vendor source), and the fixes found on the phone.
- `apply.py KERNEL-TREE STACK-TREE` copies the stack into a kernel tree, applies the patch and
  hooks it into the build. `tools/mainline-kernel-build.sh` calls it.

The device-tree nodes the stack needs are in `port/mainline-probe/mt6737t-asus-zenfone3max.dts`.
User space is the same as on the 3.18 kernel: `mtinit`, `mtdaemon` and the service
`homemini-wifi` of the device package, with the phone's own firmware in `/vendor/firmware`.

## What had to be found out

- **A cold start of the radio block.** Kernel 7.0 powers every block on at its own start and
  keeps it on. The radio's boot code needs to be switched off and on again; with a reset alone
  its chip number reads fine, but it never answers a command. The glue therefore works the
  radio's power switch itself and the device tree gives it no `power-domains` property.
- **The name of the link device.** Kernel 7.0's own serial driver claims
  `mediatek,mtk-btif`; the node is called `mediatek,btif` here, or the vendor link driver
  starts without its device and the kernel dies at start.
- **Memory for transfers.** Kernel stacks and the firmware image are no longer in memory the
  data path may hand to the hardware; such buffers go through a copy.
- **Folders.** Firmware is read from `/vendor/firmware` and the calibration from
  `/data/nvram/APCFG/APRDEB/WIFI`, as on 3.18.
- The interface is named `wlan0`, as on 3.18, so that the stored network is found.

Only Wi-Fi is built. Bluetooth, GPS and FM radio of the same chip are not.
