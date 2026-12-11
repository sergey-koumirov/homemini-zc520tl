# Native Linux on the ASUS ZenFone 3 Max (ZC520TL, `ASUS_X008D`) from a Mac

A reproducible procedure for replacing Android on this phone with Nura (formerly postmarketOS), driven from macOS on Apple Silicon. It is written for an AI agent with shell access to the Mac, assisted by a person for a few physical actions.

Two kernels are covered, and one root filesystem serves both:

- **Part A — the vendor 3.18 kernel.** The complete system: Wi-Fi, SSH, the screen. The phone lived on it first; it is kept as a rescue image.
- **Part B — kernel 7.0** from the mt6735-mainline project, with a device tree, five drivers and a start method for the processor cores written here, and MediaTek's Wi-Fi stack carried onto it. It boots the same system and adds what 3.18 cannot do properly — a capped, temperature-guarded charge, honest battery readings, a firewall, a screen that sleeps and cores that slow down while the box waits. This is the kernel the phone lives on.

**Status (2026-12-11).** On 3.18 the phone starts when power arrives, joins Wi-Fi by itself and is reached by SSH. On 7.0, its daily kernel, it does the same on all four cores, charges to its cap, shows the battery's voltage and current on its screen, slows its cores down while it waits and draws about 130 mA idle (177 mA when it ran 14 h 36 min on its battery). Its touch screen works there too, and a Wi-Fi network is typed and chosen on the glass.

How far this text has been tested: it is written from one conversion, in the order that works, not replayed from a clean start. Points that have not been run as written are marked *not verified*.

## 1. Outcome and limits

| | 3.18 (Part A) | 7.0 (Part B) |
|---|---|---|
| Processor cores | four | four (7.11) |
| Internal storage | yes | yes |
| Wi-Fi | yes | yes (7.10) |
| Access | SSH over Wi-Fi; serial port over the cable | SSH over Wi-Fi and over the cable (USB network); serial port over the cable |
| Screen | text console | text console on the bootloader's picture |
| Charging | yes, to the cell's full 4.375 V | yes, capped at 4.1 V, stopped outside 0–45 °C |
| Battery voltage and temperature | yes | yes |
| Chip temperature | yes, with slowing-down | yes, three sensors; switch-off at 99 °C, no slowing-down when hot (7.12) |
| Processor speed follows the load | not looked at | yes, three steps: 819, 409 and 205 MHz (7.16) |
| Battery percentage | **stuck at 60 %, meaningless** (rule 12) | none |
| Clock | correct (clock chip, time server over Wi-Fi) | correct from the first second (clock chip, time server over Wi-Fi; 7.13) |
| Power button shuts down | yes | yes; with the cable in, a switch-off ends in a restart (7.6a) |
| Screen goes dark by itself | no | yes, after a minute, or at once by a volume button; a volume button lights it again (7.9) |
| Touch screen | not tried | yes; a Wi-Fi network is typed and chosen on it (7.8a, 7.9a) |
| Firewall | none: `nftables` does not start | yes (7.14) |
| Log files limited | no | yes (7.14) |
| Restart when everything hangs | kernel only | kernel and user space (7.14) |
| Bluetooth, modem, audio, camera | not attempted | not attempted |

Neither kernel makes the phone safe to expose: 3.18 receives no security fixes. The device must not be reachable from the internet.

## 2. The device

| Item | Value |
|---|---|
| Model | ASUS ZenFone 3 Max ZC520TL, reports `ASUS_X008D` |
| Vendor project | `E281L` (`ro.build.flavor=full_E281L-user`) |
| SoC | MediaTek **MT6737T** (`/proc/cpuinfo`), hardware code `0x321` |
| Power-management chip | MT6328 |
| Charger chip | onsemi NCP1854, second I2C bus, address `0x36` |
| Panel | `hx8394f_hd720_dsi_vdo_boe`, 720x1280, video mode |
| Wi-Fi | MT6625L, inside the SoC |
| Stock system | Android 7.0, build `NRD90M.WW_Phone-14.01.1808.120-20180803` |
| Stock kernel | `3.18.35+`, gcc 4.9 |
| Storage, RAM | 32 GB eMMC, 2 GB |
| Security | SBC, SLA and DAA all disabled; the bootloader starts an unsigned kernel without any warning |
| Bootloader lock | `seccfg` partition blank; unlocking is **not** needed |

Partitions that matter (512-byte sectors):

| Partition | Number | Start sector | Size | Use after conversion |
|---|---|---|---|---|
| `boot` | p7 | 60416 | 16 MB | Android boot image: kernel, device tree, initramfs |
| `expdb` | p10 | 142336 | 10 MB | the 3.18 kernel writes its panic log here |
| `nvdata` | — | — | 32 MB | untouched; Wi-Fi calibration and MAC address are read from it |
| `system` | p23 | 786432 | 3.9 GB | Nura boot filesystem (512 MB used) |
| `cache` | p24 | — | 400 MB | unused |
| `userdata` | p25 | 9601024 | 24.5 GB | Nura root filesystem |

A sister variant exists: project `D281L` on MT6737M. The procedure has been run on `E281L` only. If `adb shell getprop ro.build.flavor` does not print `full_E281L-user`, the procedure must be stopped: the kernel configuration and the device trees would be wrong.

## 3. Requirements

Host:

- macOS on Apple Silicon, Homebrew, Docker Desktop, Python 3.10 or newer, about 20 GB of free disk.
- Root on the Mac is **not** required.

Actions that need a person:

1. Enabling USB debugging on the phone and accepting the authorisation prompt.
2. Removing the screen lock under Android before the work starts. The data partition is encrypted; with a PIN set, adb is unavailable after every reboot until the PIN is entered.
3. Plugging and unplugging the cable when asked, and once typing the Wi-Fi passphrase.

Everything on the phone is erased by this procedure.

## 4. Repository layout

| Path | Content |
|---|---|
| `port/linux-asus-zenfone3max/` | 3.18 kernel package: `APKBUILD`, patches, `make-config.sh`, stock device tree |
| `port/device-asus-zenfone3max/` | device package: `deviceinfo`, boot options, initramfs hook, services (serial console, Wi-Fi, screen, charger input limit), and the box's settings for SSH, the firewall, NetworkManager, the time service and log rotation |
| `port/openmttools/` | open replacements for MediaTek's Wi-Fi loader and launcher |
| `port/firmware-asus-zenfone3max/` | package recipe for the phone's own Wi-Fi firmware; the files themselves are not included |
| `port/mainline-probe/` | kernel 7.0: device tree for this phone, and an early-boot hook for the ready-built kernel |
| `kernel-drivers/` | kernel 7.0: the charger, battery, power-off and processor speed drivers, the screen's sleep, the start method for processor cores 1 to 3, the patches for the chip's temperature sensors and for the clock chip's year, and `apply.py`, which puts them into a kernel tree |
| `kernel-wifi/` | kernel 7.0: the patch that carries MediaTek's Wi-Fi stack onto this kernel and chip, and `apply.py`, which puts stack and patch into a kernel tree |
| `tools/preloader-catch.py` | answers the phone's preloader in the 0.3 s it listens at every start |
| `tools/mtk-harvest.sh` | reads all stock partitions except `userdata` and `cache` |
| `tools/mtk-run.sh` | catches the preloader and runs mtkclient commands in one session |
| `tools/mtk-write-boot.sh` | writes one image to the `boot` partition |
| `tools/mtkclient-macos-serial.patch` | three small changes to mtkclient, see 6.2 |
| `tools/serial-cmd.py` | runs commands on the phone over the USB serial port |
| `tools/wifi-join.py` | joins a Wi-Fi network, asking for the passphrase on the computer |
| `tools/watch-boot.sh` | reports what the phone shows on USB while it starts |
| `tools/pmb/Dockerfile`, `run.sh`, `build.sh` | pmbootstrap build container and package build helper |
| `tools/mkboot.py` | packs a kernel, a device tree and an initramfs into a boot image |
| `tools/mainline-probe-build.sh` | compiles the 7.0 device tree and assembles a 7.0 boot image |
| `tools/mainline-probe-run.sh` | one test of a 7.0 boot image, with automatic return to 3.18 |
| `tools/mainline-kernel-build.sh` | builds the project's own 7.0 kernel in the container |
| `tools/mainline-flash.sh` | writes a 7.0 boot image from the running 7.0 system, with automatic return to a known-good image |
| `tools/regdump.py` | reads and writes hardware registers on the phone through `/dev/mem` |

Superseded and not to be used: `tools/mtk-flash.sh` (writes a layout that panics the kernel), `tools/mtk-lastlog.sh` and `tools/brom-dump-preloader.py` (dead ends, see section 9).

Must never be published or committed (the repository's `.gitignore` excludes all of these):

- `backup/` — the stock firmware, including the NVRAM partitions with the IMEI and radio calibration, and every built image.
- `port/firmware-asus-zenfone3max/` except its `APKBUILD` — the vendor's Wi-Fi firmware.
- `tools/pmb/device-password.txt` — the login password of the installed system.
- `tools/venv/`, `tools/mtkclient/`, `src/` — downloaded third-party trees.

## 5. Ground rules

These were each learned from a failure. Violating any of them reproduces that failure.

1. **A session started with the power button always dies.** The phone drops off USB a few seconds into any mtkclient session that began with a power-button start, or during which the button is pressed. Only two kinds of start work: a cable plugged into a switched-off phone with no button pressed, and a restart ordered by software (`adb reboot`, `reboot`, a watchdog reset).
2. **Boot-ROM mode is a dead end.** It is entered with both volume keys held while plugging in, and also after a reset ordered from preloader download mode. In it the RAM is not initialised and the preloader is not in memory, so mtkclient cannot proceed without the phone's own preloader file. Left unanswered, the boot ROM gives up after a few seconds and starts the preloader; `preloader-catch.py` relies on this.
3. **mtkclient is used over the serial port only** (`--serialport`). Raw USB access to the preloader needs root on macOS.
4. **`--debugmode` must not be used for large transfers.** It produced a 9 GB log for a 4.5 GB read.
5. **`bootopt=64S3,32N2,64N2` must be the first word of the kernel command line.** The bootloader looks for it only there; otherwise it starts the 64-bit kernel as 32-bit and the phone hangs at the ASUS logo.
6. **Only about the first 100 characters of the command line arrive.** The bootloader copies that much of the boot image's command line and drops the rest without a word. Anything that must reach the kernel follows `bootopt=` directly. The `pmos_boot_uuid=` and `pmos_root_uuid=` options that pmbootstrap appends are beyond the limit and never arrive; the early-boot scripts find the partitions without them.
7. **The 3.18 initramfs must be gzip.** Kernel 3.18 cannot unpack zstd. pmbootstrap's `lzma` setting produces an xz container, which this kernel cannot unpack either.
8. **No loop devices on 3.18.** A combined disk image written to one partition makes the initramfs run `losetup --direct-io=on`; the 3.18 loop driver then panics on the first write. Boot and root filesystems go to real partitions.
9. **ext4 without `metadata_csum_seed`.** Kernel 3.18 refuses to mount a filesystem created with current defaults. pmbootstrap drops the offending options only for packages under `device/downstream/`.
10. **Each `pmbootstrap install` creates new filesystems.** The boot and root filesystem images from one run belong together and are always written together. A full reflash also erases the stored Wi-Fi connection.
11. **macOS has no RNDIS driver.** Under 3.18 the only cable access from a Mac is the serial port added by the device package. Under the project's 7.0 kernel the cable carries a network a Mac accepts (NCM).
12. **The battery percentage under 3.18 is not real.** The vendor gauge needs an Android helper program; without it `capacity` stays at 60. Only the voltage means anything: `/sys/class/power_supply/battery/BatterySenseVoltage`, in millivolts. The phone's own software switches off at 3400 mV.
13. **Under 3.18 the charger starves the phone on a computer's USB port** unless the input limit is raised; the device package does that at every start (6.8).
14. **A Linux kernel tree cannot be unpacked on a Mac's default filesystem**: it holds file names that differ only in case. Kernels are built inside the container; trees cloned on the Mac serve for reading and for device-tree includes only.
15. **Kernel 7.0 switches off what nothing claims, 30 seconds after start.** On this phone that took down the USB supply, the measuring converter's supply and the current gauge's supply; all three are marked always-on in the device tree (7.2). A fault that appears half a minute after start is of this kind until shown otherwise.
16. **The hardware watchdog's interrupt stays out of the device tree, and the driver sets its own mode.** With the interrupt, the kernel's driver sets the hardware to half the time (5 of 10 seconds: a warning interrupt, then the reset) while the kernel feeds every 5 seconds by its own clock — no reserve. A clock slowed by 1 % then feeds 50 ms late; the phone stops without a message and is reset 5 seconds later. It looked like a kernel that freezes when its clock's speed changes. In this tree the interrupt is removed and the driver replaces the bootloader's two-stage mode (7.14); with only one of the two changes, either the reserve is missing or every reset takes twice the set time.
17. **Once unused clocks are switched off, the kernel's clock table must not be read.** `/sys/kernel/debug/clk/clk_summary` reads registers of blocks whose clocks are off, and a processor stalls on the first of them.
18. **A register of the picture block is not touched while its clock is off.** The block (`0x14000000` to `0x14017fff`: the picture path's clock switches, the link to the panel, the link's clock generator) answers only while its clock source (`VENCPLL`) runs, and the link's registers only while the link's own clock switches are open too. Any other access never returns and the core hangs; a storage write is then stranded on that core (`msdc_request_timeout: aborting cmd=25`), `rcu_sched detected stalls` follows, and the phone restarts. The clock block itself (`0x10209000`) always answers: the source's state is read there first (7.8).

## 6. Part A — the system on the 3.18 kernel

All commands are run from the repository root unless stated otherwise.

### 6.1 Host tools

```bash
brew update
```

```bash
brew install --cask android-platform-tools
```

```bash
brew install libusb
```

`brew update` first matters: a stale catalogue fails with a 404 on the platform-tools download.

### 6.2 mtkclient

```bash
mkdir -p tools src backup && git clone https://github.com/bkerler/mtkclient tools/mtkclient
```

```bash
git -C tools/mtkclient checkout f591dcffa90684ea6e6973c373dd06a8a0a5c640 && git -C tools/mtkclient apply ../mtkclient-macos-serial.patch
```

```bash
python3 -m venv tools/venv && tools/venv/bin/pip install pyusb pycryptodome pycryptodomex colorama pyserial keystone-engine capstone unicorn
```

`mfusepy` is deliberately not installed: it needs macFUSE, a kernel extension. Without it mtkclient prints "fuse library not installed" and loses only its mount command.

The patch does three things, each marked `HomeMini` in the source:

- `Port.py`: with `MTK_BROM_SYNCED=1`, a port that already completed the start sequence is accepted instead of being hammered with a new one forever.
- `seriallib.py`: with `MTK_SERIAL_TIMEOUT=3`, reads without an explicit timeout wait 3 s instead of 20 ms. Without this the upload of the second stage fails.
- `mtk_da_handler.py`: `da poke` works inside a `multi` command.

Check: `tools/venv/bin/python tools/mtkclient/mtk.py --help` prints the command list.

### 6.3 Phone preparation under Android

Performed by a person: the screen lock is removed; in Settings → About, "Build number" is tapped seven times; in Developer options, "USB debugging" is switched on; the authorisation prompt is accepted with "Always allow".

Checks, all of which must match:

```bash
adb shell getprop ro.build.flavor
```

Expected: `full_E281L-user`.

```bash
adb shell grep Hardware /proc/cpuinfo
```

Expected: `Hardware : MT6737T`.

```bash
adb shell cat /proc/version
```

Expected: `Linux version 3.18.35+`.

The Wi-Fi firmware is copied now, while Android can still be asked for it:

```bash
mkdir -p backup/adb-pull && adb pull /system/vendor/firmware backup/adb-pull/vendor-firmware
```

The four files needed later are `ROMv2_lm_patch_1_0_hdr.bin`, `ROMv2_lm_patch_1_1_hdr.bin`, `WIFI_RAM_CODE_6735` and `WMT_SOC.cfg`.

### 6.4 Reading the stock firmware

A USB hub may not charge the phone at all; a wall charger does. The battery should be well charged before this step.

The harvest script is started in the background; it waits for the preloader:

```bash
sh tools/mtk-harvest.sh
```

The trigger that was used: the phone is switched off, and the cable is plugged in with no button pressed.

The alternative, *not verified* for this step, is a restart by software with the cable already in:

```bash
adb reboot
```

Expected in `backup/preloader-catch.log`: `start sequence accepted` and `CAUGHT`. The read takes about 20 minutes at 3 MB/s and leaves 24 files, 4.51 GB, in `backup/stock/`. The cable and buttons must not be touched until it ends.

Afterwards the phone sits in the finished session with a dark screen. It is returned to Android by unplugging the cable and holding the power button until the ASUS logo appears.

Verification: every file size must equal the size in the partition table (`backup/stock/gpt.bin`); checksums are recorded:

```bash
(cd backup/stock && shasum -a 256 *.bin > SHA256SUMS)
```

### 6.5 Parts taken from the stock boot image

The boot parameters:

```bash
docker exec homemini-pmb pmbootstrap bootimg_analyze /work/backup/stock/boot.bin
```

Expected: page size 2048, base `0x40078000`, kernel `0x00008000`, ramdisk `0x03f88000`, second `0x00e88000`, tags `0x0df88000`. These are already in `port/device-asus-zenfone3max/deviceinfo`. Different values mean a different firmware build; `deviceinfo` must then be updated.

The stock device tree. The one in the kernel source is an older revision with different interrupt pins and missing touch, charger and sensor nodes, so the stock one is appended to the kernel instead:

```python
import struct, zlib
b = open("backup/stock/boot.bin", "rb").read()
ksz, = struct.unpack_from("<I", b, 8)
page, = struct.unpack_from("<I", b, 36)
d = zlib.decompressobj(31)
d.decompress(b[page:page + ksz])
open("port/linux-asus-zenfone3max/E281L-stock.dtb", "wb").write(d.unused_data)
```

For build `14.01.1808.120` the result is 76383 bytes.

### 6.6 Build container

pmbootstrap does not run on macOS. A privileged Linux container is used; `/dev` of Docker's VM is shared into it so that partition devices of loop images appear.

```bash
sh tools/pmb/run.sh
```

```bash
docker exec homemini-pmb bash -c 'yes "" | pmbootstrap init'
```

The first `init` clones the package tree and takes several minutes. The versions used were pmbootstrap 3.12.1 and the package tree of 2026-11-26.

### 6.7 Kernel package

The kernel source is cloned on the host only to generate the configuration:

```bash
git clone --depth 1 https://github.com/asus-mt6737-dev/android_kernel_asus_mt6737 src/kernel
```

Warnings about colliding paths are rule 14 at work and harmless here; the build itself happens inside the container.

```bash
sh port/linux-asus-zenfone3max/make-config.sh src/kernel
```

Why the configuration is assembled rather than taken as is: the source's `E281L_defconfig` is a generic reference-board stub (wrong panel, wrong sensors) and does not compile. `make-config.sh` takes the device options from the sister project's `D281L_defconfig` and switches the SoC-level choices to E281L. The result was confirmed against the stock kernel: it contains the same panel, touch, charger and TEE drivers and none of the reference-board ones.

What the package changes in the source:

| Change | Reason |
|---|---|
| `config`: `CONFIG_CROSS_COMPILE=""` | the stock value forces Android's own toolchain |
| `config`: no `WIND_ASUS_BATTERY_LIFE_SUPPORT` | its code does not compile |
| `add-missing-wind-asus-kconfig.patch` | eleven Wind/ASUS options are used by the drivers but declared in no Kconfig file |
| `fix-himax-tp-lcm-name.patch` | the touch driver expects a variable `tp_lcm_name` that exists nowhere in the source |
| `charger-start-is-normal-boot.patch` | a start caused by plugging in the charger is treated as an ordinary start. Without it the bootloader's "switched-off charging" mode reaches the kernel, the USB gadget is forced to a dummy device (`0e8d:20ff`) and the running system cannot be reached over the cable. With it, power arriving on the cable boots the system, which an unattended box needs after a power cut |
| `fix-mtkfb-console-palette.patch` | the display driver computes the palette size as `1 << bits_per_pixel`; at 32 bits per pixel that is 1 on arm64, so every console colour except black was rejected and all text was drawn black on black. The boot penguins were visible without the patch because they do not use the palette |
| `APKBUILD`: stock device tree appended | see 6.5 |

```bash
sh tools/pmb/build.sh linux-asus-zenfone3max
```

Expected last lines: `DONE!` and `exit=0`. The package holds `boot/vmlinuz`, about 6.9 MB.

`build.sh` copies the package from `port/` into `device/downstream/` of the package tree. The category matters, see rule 9.

### 6.8 Device, Wi-Fi and firmware packages

The four firmware files of 6.3 are copied into `port/firmware-asus-zenfone3max/`. Then, in this order:

```bash
sh tools/pmb/build.sh openmttools
```

```bash
sh tools/pmb/build.sh firmware-asus-zenfone3max
```

```bash
sh tools/pmb/build.sh device-asus-zenfone3max
```

What the device package carries beyond the usual:

| File | Purpose |
|---|---|
| `00-asus-bootopt.conf` | installed to `/usr/lib/kernel-cmdline.d/`; sorts before Nura's `00-base.conf`, which puts `bootopt=` first (rule 5) |
| `deviceinfo_initfs_compression="gzip"` | rule 7 |
| `deviceinfo_create_initfs_extra="true"` | moves everything not needed to find the root filesystem into a second file, so that kernel and initramfs fit the 16 MB boot partition (8.2 MB used) |
| `initfs-hook.sh` | adds a serial port (CDC ACM) to the 3.18 USB gadget in the initramfs |
| `homemini-usb-serial` service | login prompt on `/dev/ttyGS0` in the running system |
| `homemini-wifi` service | starts the radio (6.12) |
| `homemini-matrix` service, `homemini-status` | the screen (6.13, 7.9) |
| `homemini-charge.start` | run at every start: sets the charger's input limit to 500 mA. The 3.18 kernel takes a computer's USB port for a "charging host" and then leaves the limit at 100 mA, less than the running phone uses, so the battery drains on the cable. Measured: about 100 mA into the battery before, about 500 mA after |
| post-install script | enables the services and `acpid` (the power button then shuts the system down) |

The initramfs hook once started a root shell without a password on the serial port during early boot, as a bring-up aid. It is removed.

The other two packages:

- `openmttools` builds `mtinit` and `mtdaemon`, open replacements for MediaTek's `wmt_loader` and `wmt_launcher` (the stock binaries are linked against Android's C library). One patch: the patch file is handed to the kernel by its full path, because this kernel opens it directly instead of going through the firmware loader.
- `firmware-asus-zenfone3max` installs the four files to `/vendor/firmware`, the path compiled into the drivers.

### 6.9 Images

A login password is generated into a file and never printed:

```bash
(umask 077; python3 -c "import secrets;print(secrets.token_urlsafe(12))" > tools/pmb/device-password.txt)
```

Configuration. `service_manager` must be `openrc`: systemd does not run on kernel 3.18.

```bash
docker exec homemini-pmb bash -c 'for kv in "device asus-zenfone3max" "hostname homemini" "service_manager openrc" "ui console" "extra_packages wpa_supplicant,iw,rsync,htop"; do pmbootstrap config $kv; done'
```

`boot_size` stays at its default of 512; smaller values are rejected.

```bash
docker exec homemini-pmb bash -c 'yes "" | pmbootstrap install --split --password "$(cat /work/tools/pmb/device-password.txt)"'
```

```bash
docker exec homemini-pmb bash -c 'mkdir -p /work/backup/ours && cp ~/.local/var/pmbootstrap/chroot_rootfs_asus-zenfone3max/boot/boot.img ~/.local/var/pmbootstrap/chroot_native/home/pmos/rootfs/*.img /work/backup/ours/'
```

Three files result: `boot.img` (about 8.2 MB), `asus-zenfone3max-boot.img` (512 MB), `asus-zenfone3max-root.img` (about 700 MB).

Checks before anything is written to the phone:

```bash
strings backup/ours/boot.img | grep -m1 bootopt
```

The line must **start** with `bootopt=64S3,32N2,64N2`.

```bash
docker exec -u root homemini-pmb sh -c 'apk add -q e2fsprogs-extra; dumpe2fs -h /work/backup/ours/asus-zenfone3max-root.img 2>/dev/null | grep "Filesystem features"'
```

The list must contain neither `metadata_csum` nor `metadata_csum_seed`.

The ramdisk inside `boot.img` must start with the gzip magic `1f 8b`, and `boot.img` must be smaller than 16777216 bytes.

### 6.10 Writing to the phone

Target partitions: `boot.img` → `boot`, the boot filesystem → `system`, the root filesystem → `userdata`.

`mtk-run.sh` is started in the background; mtkclient needs absolute paths:

```bash
I="$PWD/backup/ours"; sh tools/mtk-run.sh "w boot,system,userdata $I/boot.img,$I/asus-zenfone3max-boot.img,$I/asus-zenfone3max-root.img;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209" mtk-flash
```

Then the phone is restarted by software (`adb reboot` under Android; `sudo reboot` once Linux runs), or its cable is pulled and plugged in again with no button pressed.

The write takes about two minutes at 10 MB/s. The two `da poke` commands write the SoC watchdog registers and make the phone restart by itself; without them it stays in the session until the cable is pulled.

### 6.11 First start

`sh tools/watch-boot.sh 300` shows the sequence on USB:

| Time | USB | Meaning |
|---|---|---|
| 0 s | `0e8d:2000` for about 3 s | preloader |
| about 24 s | `18d1:d001` | initramfs has set up the USB gadget |
| about 28 s | additionally a serial port `/dev/cu.usbmodem*` | the hook added the serial function |

On the screen: the ASUS logo, then four penguins (one per CPU core), a blinking console until the screen service starts, then falling symbols.

About a minute after start the serial port answers with:

```
Welcome to Nura!
Kernel 3.18.35 on an aarch64 (/dev/ttyGS0)
homemini login:
```

Commands are run through it with the following. The script picks the serial port by the phone's USB vendor id; `PHONE_PORT=/dev/cu.usbmodemXXXX` names it by hand.

```bash
tools/venv/bin/python tools/serial-cmd.py --login 'uname -a' 'df -h /'
```

Expected: `Linux homemini 3.18.35 ... aarch64`, and a root filesystem of 23.8 GB with about 22 GB free; it is grown to the partition size on the first start.

Root commands need the login password; `--sudo` hands it to `sudo` once, after which `sudo -n ...` works in that call. The system has `sudo`, not `doas`.

Switching on and off:

- Power on the cable starts the phone (the charger-start patch); it is up on Wi-Fi about 70 seconds later.
- One press of the power button shuts it down cleanly. With the cable plugged in it starts again at once; it stays off only with the cable out.
- Pulling the cable alone does not stop it: it keeps running on its battery.

### 6.12 Wi-Fi

The radio is started by the service `homemini-wifi`. Its steps, in the order stock Android uses:

1. The `nvdata` partition is mounted read-only on `/data/nvram`. The driver reads its calibration and the phone's own MAC address from `/data/nvram/APCFG/APRDEB/WIFI`.
2. `mtinit -safe` initialises the connectivity drivers; `/dev/stpwmt` and `/dev/wmtWifi` appear. It must run once per start: a second run crashes the phone, and `-safe` skips it when the devices exist.
3. `mtdaemon -p /vendor/firmware` is kept running. It powers the chip on and answers the driver's request for the patch files.
4. After a pause, `echo 1 > /dev/wmtWifi` switches the Wi-Fi function on and `wlan0` appears. Sent before the chip is patched, this write fails with an I/O error; the service waits and retries.

Check after a start:

```bash
tools/venv/bin/python tools/serial-cmd.py --login --sudo 'rc-service homemini-wifi status' 'ip -br link show wlan0' 'sudo -n nmcli dev wifi list | head -5'
```

Expected: `status: started`, `wlan0` with a vendor MAC address (not zeros), and a list of networks. NetworkManager and `wpa_supplicant` are part of the image and take the interface over by themselves.

Joining a network. The script asks for the network name and the passphrase on the computer and passes them to NetworkManager over the serial port, so the passphrase is not written down anywhere on the computer:

```bash
tools/venv/bin/python tools/wifi-join.py
```

It prints the address the phone received. From then on the phone is reached with `ssh user@<address>`; the SSH key of the building computer was installed with the image. The connection is stored on the phone and restored at every start: the phone answered pings again 66 seconds after `reboot`, untouched, and again after a night switched off. Further networks are added with the same script (*not verified* with more than one stored).

### 6.13 The screen under 3.18

Three things are needed before the screen shows the text console:

- the palette patch (6.7);
- the panel self-check switched off: it fails on this kernel and resets the panel every two seconds, seen as blinking. `printf 'esd_check:0' > /sys/kernel/debug/mtkfb` stops it until the next start;
- `msm-fb-refresher`, which the device package pulls in. `homemini-matrix` starts it, and only on this kernel: on 7.0 the picture is painted without it, and there it cost 44 mA (7.16). *Not verified on 3.18 since that change.*

The service `homemini-matrix` switches the self-check off, loads a 16x32 font (45 columns by 40 rows), disables console blanking and runs `cmatrix` on virtual terminal 8, as a sign that the box is up. Until it starts, late in the boot, the picture blinks. `rc-update del homemini-matrix default` turns the service off; the lit screen costs power.

What the console has drawn can be checked without looking at the phone, by reading the video memory (720x1280, 4 bytes per pixel in R, G, B, A order, 2944 bytes per line):

```bash
ssh user@<address> 'sudo dd if=/dev/fb0 bs=2944 count=1280' > screen.raw
```

### 6.14 Updating the phone in place

Once the phone is on the network, packages are updated without a reflash, which keeps the stored Wi-Fi connection. A rebuilt package is taken from the container (`~/.local/var/pmbootstrap/packages/edge/aarch64/`), copied to the phone and installed with `sudo apk add --allow-untrusted <file>.apk`.

After a kernel update the new boot image is only a file, `/boot/boot.img`; it has to be written to the boot partition by hand:

```bash
sudo dd if=/boot/boot.img of=/dev/mmcblk0p7 bs=1M conv=fsync
sudo cmp -n $(stat -c %s /boot/boot.img) /boot/boot.img /dev/mmcblk0p7 && echo VERIFIED
```

`mmcblk0p7` is confirmed first with `cat /sys/class/block/mmcblk0p7/uevent` (expected `PARTNAME=boot`). If the phone does not come back after such an update, the images from 6.9 are written again with the catcher (6.10).

## 7. Part B — kernel 7.0

Part B starts from a phone that runs Part A and is on Wi-Fi. Only the `boot` partition changes between the two kernels; the filesystems are shared. `<address>` is the phone's Wi-Fi address under 3.18.

### 7.1 Sources and a copy of the 3.18 boot partition

The mainline tree for this chip family, on the Mac, for reading and for device-tree includes (rule 14):

```bash
git clone --depth 1 -b mt6735-stable-7.0.y https://gitlab.com/mt6735-mainline/linux.git src/linux-mt6735
```

The way back to 3.18 is a copy of the working boot partition, taken first:

```bash
mkdir -p backup/mainline && ssh -t user@<address> 'sudo dd if=/dev/mmcblk0p7 of=/tmp/bootpart.img bs=1M && sudo chmod 644 /tmp/bootpart.img'
```

```bash
scp user@<address>:/tmp/bootpart.img backup/mainline/boot-partition-3.18.img && scp user@<address>:/boot/initramfs backup/mainline/initramfs-3.18.gz
```

The same file serves as the template for new boot images (load addresses, page size), and the 3.18 initramfs is reused as it is: its scripts handle both kernels.

### 7.2 The device tree

`port/mainline-probe/mt6737t-asus-zenfone3max.dts`, derived from the tree's `mt6737t-samsung-grandpplte.dts` (same SoC). What it holds and why:

| Part | Reason |
|---|---|
| processor cores 1 to 3 with `enable-method = "mediatek,mt6735-smp"` | the firmware starts a core only halfway (7.11) |
| `memory` node | a placeholder; the bootloader rewrites it with the real two banks, about 1.9 GB |
| `ramoops` at `0x43f10000` with zone sizes `0x1000`, `0x10000`, `0x1000`, `0x10000` | the same address and sizes the 3.18 kernel uses, so that 3.18 can show this kernel's console log after a failed start (9). Without the sizes nothing is kept |
| `mmc0`, `usb2`, `usb2phy`, `uart0`, `pwrap`, `mt6328_keys` | storage, USB, the power-management chip |
| `vusb33`, `vaux18`, `vio28`, `vaud28` always-on | rule 15; `vaud28` is the current gauge's analog supply (7.7) |
| `i2c1` with `charger@36`, and a `simple-battery` node | the charger (7.6): charge to 4.1 V at 1 A, 1000 mA from the cable, no charging outside 0–45 °C |
| `touchscreen@48` on `i2c1`, and `vgp1` held at 2.8 V | the touch screen (7.8a) |
| `vproc` between 0.95 and 1.10 V, and both supplies named in `cpu0` | the cores' supply for the three speeds (7.16) |
| display power domain deleted from the `spm` node | the screen (7.8) |
| `simple-framebuffer` at `0xbb330000` | the screen (7.8) |
| `btif`, `btif_tx`, `btif_rx`, `consys`, `wifi`, and a compatible on the radio's reserved memory | Wi-Fi (7.10) |
| `vtcxo_1` always-on | on under 3.18 and kept on here; not proven necessary |
| `adc`, `efuse`, `thermal` and `thermal-zones` | the chip's temperature sensors and the switch-off limit (7.12) |
| `clocks` in the `simple-framebuffer` node: the display path's nine, the backlight's, and the memory mapper's (`m4u`) | the picture needs them, and the kernel switches off every clock nothing claims (7.3) |
| `rtc` under the power-management chip | the clock chip (7.13) |
| `backlight`, and the display's light block `disp_pwm` switched on, without its power domain | the screen's light as a system device (7.9) |
| `keypad@10003000` | the two volume buttons (7.9) |
| `screen-sleep@14011000`: the registers of the link to the panel and of its clock generator, and a reference to the picture path's clock switches (`mmsys`) | the screen's sleep (7.8) |
| `no-sd`, `no-sdio` in `mmc0`; the multimedia nodes `m4u` and `smi` disabled; a second-level cache node | each removes lines of the startup log: card probing on the built-in storage, drivers waiting for the display block this tree leaves out, an incomplete cache description |

### 7.3 Boot images

`tools/mkboot.py` packs a kernel with an appended device tree and an initramfs into an Android boot image, taking the addresses from a template. `tools/mainline-probe-build.sh` compiles the device tree (preprocessed on the Mac with `clang -E`, compiled with `dtc` in the container) and calls it:

```bash
KERNEL=backup/mainline/vmlinuz-own sh tools/mainline-probe-build.sh boot-7.0.img "cmdline=bootopt=64S3,32N2,64N2 ignore_loglevel"
```

The image appears in `backup/mainline/`. The command line is given whole and stays under 100 characters (rule 6).

The first images also carried `clk_ignore_unused` and `pd_ignore_unused`, which forbid the kernel to switch off clocks and power domains that no driver claims. They are gone, and about 55 unused clocks really go off. Two things had kept them:

- Without `clk_ignore_unused` the kernel died two seconds after start. It switched the display's clocks off one by one, and right after the display's bus clock (`smi_common`) the next read of a multimedia register stalled the processor. The clocks of the bootloader's display path and of the backlight are named in the `simple-framebuffer` node now, and the kernel keeps them.
- With those kept, the start went through and the screen went dark: the phone ran, but the display started frames and never finished one. The kernel had also switched off the memory mapper's clock (`m4u`), through which the display fetches the picture. It is named in the same node.

Which clock is the fatal one was found by letting the kernel print every switch-off: `tp_printk trace_event=clk:clk_disable` on the command line, and the console log of the failed start read afterwards (section 9).

Without `KERNEL=` the script uses the ready-built kernel of 7.4. A second small archive is appended to the initramfs to replace the device hook (the kernel unpacks concatenated archives in order); that hook matters for the ready-built kernel only.

The template's load address, `0x40080000`, is not on the 2 MB boundary kernel 7.0 asks for ("Kernel image misaligned at boot"). For the project's own kernel the script therefore writes `0x40200000` into the image header (`kaddr=` of `tools/mkboot.py`); the bootloader honours it.

### 7.4 A first test with the ready-built kernel

The Nura package tree carries this kernel ready-built (`linux-postmarketos-mediatek-mt6735`, 7.0.10 at the time). It is enough to prove that the phone starts and sees its storage, before anything is compiled:

```bash
ssh user@<address> 'cd /tmp && apk fetch linux-postmarketos-mediatek-mt6735'
```

```bash
scp 'user@<address>:/tmp/linux-postmarketos-mediatek-mt6735-*.apk' backup/mainline/ && mkdir -p backup/mainline/apk && tar -xzf backup/mainline/linux-postmarketos-mediatek-mt6735-*.apk -C backup/mainline/apk
```

```bash
sh tools/mainline-probe-build.sh boot-probe.img "cmdline=bootopt=64S3,32N2,64N2 clk_ignore_unused pd_ignore_unused ignore_loglevel"
```

```bash
PHONE=user@<address> sh tools/mainline-probe-run.sh boot-probe.img
```

The two options stay on this command line: the ready-built kernel was not tried without them.

The run script writes the image to the boot partition from the running 3.18 system, restarts the phone and watches USB. If the new kernel's USB device appears it stops there. Otherwise it writes the 3.18 boot image back through the catcher (the phone restarts by its watchdog every 20 seconds when the kernel is dead, which gives the catcher its chance) and fetches the console log the test kernel left.

This kernel has the old `g_cdc` gadget built in (USB id `0525:a4aa`, a network and a serial port). The replaced hook puts a root shell on that serial port and does not return, so the start stops in the initramfs:

```bash
tools/venv/bin/python tools/serial-cmd.py 'uname -r' 'grep -c mmcblk0p /proc/partitions'
```

Expected: `7.0.10` and `26`. `reboot -f` over this port may need repeating.

### 7.5 The project's own kernel

Built in the container, from the same tree and the same configuration as the ready-built one, plus the drivers of `kernel-drivers/` and the Wi-Fi stack of `kernel-wifi/` (7.10), with the input event interface built in instead of being a module, and minus `g_cdc`. No modules of this kernel are installed on the phone, so whatever is needed has to be built in. Once:

```bash
docker exec -u root homemini-pmb apk add clang lld llvm make flex bison bc perl openssl-dev elfutils-dev linux-headers findutils diffutils python3 git tar xz gawk musl-dev build-base
```

```bash
docker exec homemini-pmb sh -c 'mkdir -p ~/kbuild && cd ~/kbuild && git clone --depth 1 -b mt6735-stable-7.0.y https://gitlab.com/mt6735-mainline/linux.git linux && cp ~/.local/var/pmbootstrap/cache_git/pmaports/device/testing/linux-postmarketos-mediatek-mt6735/config-postmarketos-mediatek-mt6735.aarch64 linux/.config'
```

Then, and after every change to a driver:

```bash
sh tools/mainline-kernel-build.sh
```

The first build takes several minutes; later ones seconds. The result is `backup/mainline/vmlinuz-own`, about 9.3 MB. The script runs `kernel-drivers/apply.py`, which copies the sources into `drivers/power/supply/`, `drivers/power/reset/` and `drivers/video/backlight/` (the screen's sleep, 7.8) and edits existing files: the `Kconfig` and `Makefile` of both folders, and the sub-device list of the power-management chip's core driver (`drivers/mfd/mt6397-core.c`), which creates its sub-devices from a fixed list. It also puts `mt6735_smp.c` into `arch/arm64/kernel/` and adds it to that folder's `Makefile` and to the list of start methods in `cpu_ops.c` (7.11), and applies `auxadc-thermal-mt6735.patch` to the kernel's MediaTek sensor driver (7.12). The build script switches on `MTK_SOC_THERMAL` and `NVMEM_MTK_EFUSE` for it. For the clock chip (7.13) `apply.py` adds a sub-device to the same list and applies `rtc-mt6397-year-1968.patch`, and the build script builds the driver in. One more edit goes to the driver of the link to the power-management chip (`mtk-pmic-wrap.c`): it enabled a watchdog source that the bootloader and the 3.18 kernel keep off, and that source fired once at every start ("unexpected interrupt"). A further edit goes to the hardware watchdog's driver (`drivers/watchdog/mtk_wdt.c`): it sets its own mode when it takes over the watchdog the bootloader left running (rule 16). And one to the list of the power-management chip's interrupts (`include/linux/mfd/mt6328/core.h`), which gets the chip's real numbers (7.13). And two to the power-management chip's regulator table (`drivers/regulator/mt6328-regulator.c`): the processor supply's voltage register and the memory supply's on-bit (7.12). `apply.py` also puts `mt6735_cpufreq.c` into `drivers/cpufreq/` with its `Kconfig` entry, and the build script switches it on (7.16). The build script also switches on the kernel's own driver for the touch chip (7.8a). Two drivers are left out of the build because they only complain on this phone: the chip-information driver and the display driver.

Why `g_cdc` is left out: it holds the USB port, and the early-boot scripts then cannot set up their own gadget. Without it they create a USB network (NCM) that a Mac accepts, the start runs through to the full system, and the phone is reached with:

```bash
ssh user@172.16.42.1
```

The Mac receives `172.16.42.2` from the phone by itself.

**A name and a shared connection on the set-up Mac.** A login takes 0.3 to 0.5 s over the cable and 0.5 to 0.8 s over Wi-Fi; nothing in it is slow. What repeats can ride on one connection kept open: with the entry below in `~/.ssh/config`, `ssh homemini` (and `scp`) tries the cable first and the Wi-Fi address after two seconds, and every command after the first takes 0.05 s. The connection closes itself after ten idle minutes.

```
Host homemini
    User user
    HostKeyAlias 172.16.42.1
    ProxyCommand sh -c 'nc -z -G 2 172.16.42.1 22 >/dev/null 2>&1 && exec nc 172.16.42.1 22; exec nc <Wi-Fi address> 22'
    ControlMaster auto
    ControlPath ~/.ssh/cm-%C
    ControlPersist 10m
    ServerAliveInterval 10
    ServerAliveCountMax 3
```

The Wi-Fi address is written as a number: the box's name does not get through to the Mac over Wi-Fi (section 11). The project's tools keep using the cable's address directly. Writing a new boot image from the running 7.0 system, with no return to 3.18 in between:

```bash
scp backup/mainline/boot-7.0.img user@172.16.42.1:/tmp/b.img && ssh -t user@172.16.42.1 'sudo dd if=/tmp/b.img of=/dev/mmcblk0p7 bs=1M conv=fsync && sudo reboot'
```

`tools/mainline-flash.sh IMAGE` does the same with a safety net: it checks what was written, waits for the phone to answer, and otherwise writes `backup/mainline/boot-mainline-good.img` back through the catcher. It asks the phone over the cable and, at the Wi-Fi address learnt before the restart, over Wi-Fi: a locked Mac gives a restarted phone no cable network (section 8), and then it reports `UP over Wi-Fi only`. That file is a copy of the last image known to start.

Back to 3.18, from either kernel: the same command with `backup/mainline/boot-partition-3.18.img`. If the phone is unreachable, the catcher writes it (`sh tools/mtk-run.sh "w boot <absolute path>;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209"`), on a restart or on a cable pulled and plugged in again.

### 7.6 The charger driver

`kernel-drivers/ncp1854_charger.c`, compatible `onnn,ncp1854`. The chip runs its own charge cycle; the driver sets the limits, switches charging on, reports, and reads the chip every ten seconds. The chip's own datasheet could not be fetched: register layout and value tables follow MediaTek's 3.18 vendor driver, and what was measured on the phone. The datasheet of the sister chip NCP1855, which has the same registers, was read later and is named where it is used. State numbers never seen on the phone are marked in the source as remembered, not verified.

Under `/sys/class/power_supply/ncp1854-charger/`:

| File | Meaning |
|---|---|
| `status` | `Charging`, `Full`, `Not charging`, `Discharging` |
| `health` | `Good`, `Overheat`, `Cold` — the driver's own temperature decision |
| `constant_charge_voltage` | target voltage, writable; 3.3 V to 4.475 V in steps of 25 mV |
| `constant_charge_current` | charge current, writable; 450 mA to 1.9 A |
| `input_current_limit` | what is taken from the cable, writable; 100 mA, 500 mA, or 700 mA to 2 A |
| `charge_term_current` | where the chip calls the battery full |
| `charge_state` | the chip's own state by name: `pre-charge`, `constant current`, `constant voltage`, `done`, `standby`, `halted` and others. Not a standard file of the power-supply class, which has one word, `Charging`, for all phases |

What the driver had to learn:

- **The chip starts with interrupt flags pending and stays halted until they are read.** The driver reads them at start and whenever it finds the chip halted.
- **The input limit has two fields.** With the second at zero the first decides, 100 mA or 500 mA; the vendor driver's own table gets this wrong, which is the starvation of rule 13.
- **Temperature.** Every ten seconds the driver asks the battery driver for the temperature and stops charging outside the battery's `operating-range-celsius` (0 to 45 °C here), resuming 3 °C inside it. Tested by setting the upper limit to 30 °C with the battery at 36.7 °C: the log said `battery at 36.7 C: charging stopped`, `status` became `Not charging`, `health` `Overheat`, and the voltage sagged; with the limit back at 45 °C charging resumed. The upper limit lies close to this box's everyday warmth: at 60 starts the battery read 34 to 43 °C whenever the box had been running (at any voltage from 3.72 to 4.11 V), and on battery alone it once reached 45.2 °C; in a warm place charging will pause often. Without a temperature reading the driver charges unguarded and says so once in the log.
- **The chip forgets its settings the moment the cable goes.** Read from the chip with the cable out: the charge voltage back at 3.60 V, the input limit at 100 mA, the end-of-charge level at 150 mA. A driver that sets them at start only leaves a re-plugged, running phone at these values: the chip then holds the battery at 3.6 V, the battery gives 230 to 290 mA with the cable in, and `status` says `Full` — a box that looks plugged in and full while it empties. A pull of two seconds is enough. It is by the book: the datasheet of the sister chip NCP1855, which has the same registers, lists every settable one as reset in the "OFF STATE". Every ten seconds the driver therefore looks at one bit that only its own set-up writes (the charge time-out switch) and, with a cable in and the bit gone, writes everything again, with the line `the settings were lost with the cable: written again`. Tested (2026-12-10): cable out for 38 seconds, settings back 5 seconds after its return and the battery taking 0.19 A; cable out for 2 seconds, which the driver's own ten-second look never saw as "off": settings back 6 seconds later, the battery taking 0.56 A. Values written by hand into the files above are lost with the cable too; what returns are the device tree's.
- **The input limit decides whether the battery gains at all.** This kernel has no power saving for the chip yet, and the running phone uses nearly all of 500 mA: the battery stood at 3.84 V for ten minutes. The device tree first asked for 800 mA; with Wi-Fi running that was again too little (the voltage stood near 3.96 V), and it asks for 1000 mA now, which is more than a plain USB 3 port has to give (900 mA). The chip lowers its draw by itself if the cable voltage sags. Measured on a Mac's port: 3.96 V at 800 mA, 4.01 V at 1000 mA, 4.03 V at 1200 mA, each within 20 seconds of the change.

**`Charging` / `constant voltage` is this box's resting state, and `done` is never reached.** The chip reports `done` when the current through its measuring resistor is under `charge_term_current` (200 mA) with the battery near the target. The phone itself is fed through that same resistor (the datasheet of the sister chip NCP1855 draws the system behind it), and this box never sleeps: idle, with the screen dark, the chip measures between 225 and 250 mA. Found by setting the threshold directly in the chip: at 225 mA it stayed in `constant voltage`, at 250 mA it reported `done` within seconds.

**`Full` comes from the battery's own current.** The battery driver's gauge (7.7) sees what goes into the battery alone. Every ten seconds the charger driver asks it: with the chip in `constant voltage`, the battery under the same end-of-charge level (`charge_term_current`, 200 mA) and within one voltage step (25 mV) of the target, three readings in a row, `status` becomes `Full`, with one line in the log; it stays so until the chip leaves that phase. `charge_state` goes on showing the chip's own phase, and charging itself is not touched. The voltage is asked because a lit screen and busy cores take the cable's current first: the battery then got 0.09 to 0.12 A at 4.01 to 4.04 V while the chip still named its phase `constant voltage`. Tested: lit and busy for a minute, the status stayed `Charging`; on the charge of 2026-12-08 the battery's current fell from 0.46 A to 0.2 A in 55 minutes, and the log said `the battery takes 199 mA at 4105 mV: full`. The chip's own `done` was not seen.

`done` is not wanted here either. This phone has no battery switch (the chip's status bit says so), so in `done` the charger stops and the phone runs from the battery; the voltage fell to 3.98 V at once, which is the chip's restart level (97 % of the target), and charging began again 40 seconds later, to end again 40 seconds after that. In `constant voltage` the charger feeds the phone and holds the battery at 4.10 V, with no such cycling. The stock system reaches `done` because a sleeping phone draws far less than 200 mA.

Only `standby`, `constant voltage`, `done` and the fault state were seen on the phone; the other names follow the sister chip's datasheet.

**Low battery.** With no cable, the driver reads the battery every 10 seconds and switches the phone off in an orderly way at the third reading in a row under the level in the device tree (`voltage-min-design-microvolt`, 3.40 V). With a cable in it never does. Tested with a boot image whose only difference was the level raised to 4.05 V: 20 seconds after the driver saw the cable go, it wrote `battery at 3996 mV and no cable: switching off`, the services stopped in 7 seconds, the phone was off and stayed off until the cable returned. At the real level (2026-12-07): 8 h 47 min after the cable went, `battery at 3396 mV and no cable: switching off`; the phone stayed off for 8.5 hours and started by itself when the cable returned, the battery at 3544 mV. Again on 2026-12-08, from a full charge and with the lower draw of 7.16: 14 h 36 min, then `battery at 3371 mV and no cable: switching off`. The first test showed that the battery's 4.10 V is the charger's doing: with the cable out it read 4.00 V at once.

That charging is real, not only reported, was shown by measurement: charging to 4.1 V the battery stood at 3867 mV; with the target lowered to 3.6 V the chip stopped, reported `Full`, and the voltage fell to 3686 mV; back at 4.1 V it returned to 3870 mV.

### 7.6a Switching off

Two things were missing, and the power button did nothing:

- The kernel had no way to cut the power. `kernel-drivers/mt6328_poweroff.c` adds it: the power-management chip keeps the phone on while a bit in its clock block is set, and the driver clears it, with the value the 3.18 vendor code writes.
- The button had no device file. The key driver was there, but the input event interface (`CONFIG_INPUT_EVDEV`) was a module, and without `/dev/input/event0` the button handler, busybox `acpid`, stopped at once.

**With a charger plugged in the chip does not cut the power.** The vendor's own code knows this (`mt_power_off()`: charger present, restart). The driver does the same: it clears the bit, waits a second, and if the phone still runs it prints `a charger holds the power on: restarting instead` and restarts it. An earlier version returned at that point with a warning; the kernel then fell apart in further faults and the phone stood for about two minutes. That version also waited in a way that sleeps, which is forbidden in the power-off path (`BUG: scheduling while atomic`).

Tests: `sudo poweroff` with the cable in — the phone is back about 20 seconds later, with no fault in the log. With the cable out, one press of the power button shuts the phone down and it stays off until the cable returns (confirmed on the phone; the bootloader then names `usb` as the reason for the start).

A consequence: with the cable in, the switch-off at 99 °C (7.12) and at low battery (7.6) are restarts.

### 7.7 The battery driver

`kernel-drivers/mt6328_battery.c`, a sub-device of the MT6328. It reads two inputs of the chip's measuring converter:

| File under `/sys/class/power_supply/mt6328-battery/` | Meaning |
|---|---|
| `voltage_now` | battery voltage in microvolts |
| `current_now` | current into the battery in microamperes; negative while the battery feeds the phone |
| `temp` | battery temperature in tenths of a degree Celsius, from the battery's thermistor |

The thermistor table and its pull-up resistor (61.9 kΩ to 1.8 V) are this phone's, from the device tree of the stock kernel, and sit in the driver. The first voltage reading on 7.0 was 3829 mV, against 3842 mV on 3.18 a minute earlier. The temperature has not been compared side by side with 3.18 (*not verified*): it read 35–37 °C after an hour of charging, where 3.18 had said 24–27 °C before that hour.

**The current** comes from the chip's gauge, a second converter across a resistor in the battery's ground line. The bootloader leaves it running; the driver asks for a copy of its running value at each reading. One step is 158.122 µA across 20 mΩ; this board has 10 mΩ and the vendor's correction of 77 % (`battery_meter_hal.c` and the E281L battery table of the 3.18 kernel), which gives 243.5 µA a step. The gauge needs the supply `vaud28`: without it every reading timed out, 30 seconds after start (rule 15). The scale is the vendor's, not checked against a meter (*not verified*). The driver's path for a gauge found switched off has never run.

**What the box itself draws** is read with the cable in: the charging target is set below the battery's voltage, the charger stops, and the phone runs from the battery through the gauge.

```bash
echo 3400000 > /sys/class/power_supply/ncp1854-charger/constant_charge_voltage
```

After 15 to 20 seconds `current_now` is averaged over some readings; `4100000` written to the same file resumes charging. The battery sags by about a quarter of a volt between charging and feeding: an aged cell.

There is no percentage.

### 7.8 The screen

There is no driver for this panel. The picture is the bootloader's, kept alive:

- At start the kernel runs the power-on sequence of every power domain it is told about, and for the display block that is a reset: every display register read zero afterwards and the screen was black. With the display domain deleted from the device tree, the kernel does not touch the block and the bootloader's set-up keeps running.
- The bootloader's first layer was then read from the display registers under 7.0 (`OVL0`, base `0x14007000`: layer 0 address at offset `0xf40`, pitch at `0x44`): address `0xbb330000`, 2944 bytes a line, 720x1280, four bytes a pixel with blue first. It lies just above the memory the bootloader hands to Linux. A `simple-framebuffer` node with these values gives the kernel a text console.

On the screen at start: the ASUS logo stays, then one penguin for each core, then the boot text.

**The screen asleep.** This panel keeps no picture of its own: the picture is sent to it sixty times a second, whether the light is on or not. `kernel-drivers/mt6735_screen.c` stops and restarts that in order, as the panel's switch `/sys/class/lcd/mt6735-screen/lcd_power` (4 asleep, 0 awake):

- asleep: the stream ends with the frame under way, the panel gets the standard commands "display off" and "sleep", the link's fast clock and its clock generator go off, and last the picture path's clock switches are closed;
- awake: the same backwards, every register given back the value it had. Waking takes about 0.15 s, going to sleep 0.25 s; both are the fixed pauses the panel's commands ask for.

Nothing is set up anew, so this works only on a picture the bootloader left running. The steps are those of the vendor's 3.18 code (`ddp_dsi_power_off()`, `ddp_dsi_power_on()`, and the panel's `lcm_suspend`). Four things to know:

- The clock source of the picture block (`VENCPLL`) stays on, about 4 mA: with it off no register of the block answers, the clock switches included (rule 18).
- The clock switches are closed behind the kernel's clock framework: there `simpledrm` holds them open for good.
- The kernel's picture layer calls the same switch when a program blanks the framebuffer.
- The screen's light (7.9) is another device, but it takes a change only while the picture runs. Put to sleep right after "light off", the screen stayed lit behind a sleeping panel: 432 mA, against 166 mA with 0.1 s between the two. The driver therefore lets the picture run 0.1 s longer before it stops it, and leaves the light's two clock switches open, as the vendor's code does.

Tested: the status program puts the screen to sleep by itself after a restart; the picture after a wake by button was seen by eye; an hour asleep on the cable with a storage write every 15 seconds and a wake and sleep every five minutes passed without a failed write, a stalled core or a restart (240 writes, 12 cycles). The draw is in 7.16.

A first cut of the clocks alone, without the panel's commands and the link's steps, saved 31 mA and did not come back before a restart.

### 7.8a The touch screen

The glass works on 7.0 with a driver the kernel already has.

- **The chip:** Himax HX852xES, named by the 3.18 kernel's log of this phone (`[HXTP]` lines). The stock configuration also builds a Synaptics and a FocalTech driver; they are for other panels of the model.
- **Where:** the charger's bus (`i2c1`), address `0x48`; interrupt on pin 10, active low; reset on pin 62, active low; analog supply `vgp1` at 2.8 V, digital side on `vio18`. All from the stock device tree (`touch` node, `vtouch-supply`) and the vendor driver (`HIMAX_I2C_ADDR`).
- **The driver:** `drivers/input/touchscreen/himax_hx852x.c`, option `TOUCHSCREEN_HIMAX_HX852X`, compatible `himax,hx852es`. It found the chip at the first try: `input: Himax HX852x as .../0-0048/input/input2`.
- **What it reports:** positions in the screen's own pixels, 720 × 1280, neither mirrored nor turned: taps in the four corners came as (68, 113), (587, 109), (653, 1178), (166, 1218). A stroke comes as a point about every 30 pixels.
- **Power.** The driver powers the chip only while the input device is open, and on this box it is always open: `acpid` and the status program open every `/dev/input/event*`, and with keys named in the device tree the kernel's own keyboard handler does too. The switch that works regardless is the input layer's own: `echo 1 > /sys/bus/i2c/devices/0-0048/input/input*/inhibited` closes the device under its readers and `vgp1` goes off; `0` brings it back. The status program writes it with the light: lit, `vgp1 enabled`; dark, `vgp1 disabled`. A touch therefore cannot wake a dark screen; a button does, and a touch keeps a lit one lit.
- **Not known:** which chip of the family it is; whether the three keys under the glass can be read (the stock driver names two, back and home; they are not in the device tree, and no test of them was carried out); what the powered chip draws.

### 7.9 Voltage and temperature on the screen

The service `homemini-matrix` serves both kernels. Where the battery driver exists, it runs `homemini-status` instead of the falling symbols: the battery voltage with the current into the battery beside it (`4.04v / +302ma`; negative while the battery feeds the phone), the charging target, the level at which the phone's own software switches off (3.40 V, a constant in the program), the chip's three temperatures and the battery's, the charging state with the charger chip's phase under it (7.6), and the Wi-Fi state with the name of the joined network and the box's address (asked from NetworkManager), refreshed every five seconds. The charging state is the top line; the voltage and current are drawn at three times the font's size, everything else at twice. While the screen is lit its light takes part of what the cable gives: the current into the battery reads lower then than with the screen dark.

The text console has no font taller than 32 pixels, so the program draws straight into the framebuffer: the glyphs of the console font `ter-132b`, enlarged by whole factors, with the console put into graphics mode meanwhile.

The clock shown there is right from the start (7.13).

**The light goes off after a minute, and the screen sleeps.** The status program switches the screen's light off 60 seconds after the last press of a button or touch of the glass and then puts the screen to sleep (7.8); at any press the screen wakes, then the light comes on. A volume button pressed while the screen is lit puts it to sleep at once; on the Wi-Fi pages what was typed is dropped, as after the minute. Only a press counts, not the release that follows it: the release would light the screen again. The picture is drawn first, the light follows. The power button keeps its meaning, shutting down.

- **The light.** It hangs on the display's own light block (`disp_pwm`, `0x1100e000`), which the kernel's driver for the MT8173 serves unchanged. The device tree switches the block on and adds a `pwm-backlight` node with the bootloader's own values (26 MHz in 1024 steps, full brightness), and the build script builds both drivers in. The block's power domain is taken out of its node, because the display domain is not described (7.8). The result is `/sys/class/backlight/backlight`; `bl_power` 4 is off, 0 is on. Switched off, the block keeps running at zero brightness: that is the driver's way for a light with no separate switch.
- **The volume buttons.** Only the power button is on the power-management chip; no press of a volume button reaches its second key ("home"). Both volume buttons are keys 0 and 1 of the processor's keypad block (`0x10003000`), as the stock device tree says, and the kernel had no description of it. With a node for it and the driver of its relative MT6779 built in, they arrive as volume-down and volume-up on a second input device. The node names the block's clock; without a user the kernel switches that clock off.

Tested on the phone: dark after a minute, each volume button lights it. The sleep by button (2026-12-11), with presses sent into the keypad's input device by a script: lit, volume down, dark; volume down, lit; volume up, dark, and still dark six seconds later. The same presses before the change left the screen lit. Not yet pressed by a finger.

### 7.9a Wi-Fi from the screen

A network is added and chosen on the glass, by the same program that draws the status (`homemini-status.py`). Nothing is searched for: the name is typed.

- **Getting there:** a button lights the screen; the Wi-Fi line of the status page stands in brackets, and a tap anywhere opens the page of stored networks.
- **Stored networks:** one line each, the joined one marked `>`. A tap on another joins it and makes it the preferred one from then on (`connection.autoconnect-priority`); the box goes on joining by itself whichever stored network it sees. `[ new ]` opens the second page. `[ forget ]`, then a tap on a name, removes that network from the box (`forgot`); the joined one stays and answers `in use`, since without it the box is reached by the cable only. `[ forget ]` again calls it off.
- **A new network:** two lines, `name` and `pass`; a tap on one makes it the line typed into. The keyboard has three layers (small letters, capitals, signs) behind the key `aA#`, digits on each of the first two, and `space` and `del`. The passphrase is shown as typed. An empty one means a network without a passphrase.
- **Only what worked is stored.** `[ join ]` first has the radio look around afresh (3 seconds): a name it does not see gets `not found`, and the network the box is on is left alone. A name it sees is tried for 30 seconds under a trial name. If it worked, the entry takes the network's name and replaces an older one of that name. If not, the trial is deleted, the page says `not joined` with the typed text kept, and the box goes back to the network it had.
- **In the dark nothing is kept:** a minute after the last touch the screen goes off, what was typed is dropped and the status page is back.
- **Speed:** a page of keys is drawn in 45 ms after a key (819 MHz), its first drawing takes 265 ms; the drawn lines are kept between taps.
- **Limits:** the joined network is not forgotten from the screen (`nmcli connection delete id <name>` over SSH, or another one joined first); no hidden networks; names only of the keyboard's characters; the passphrase passes to `nmcli` as an argument, readable in the process list for the seconds the attempt takes.
- **Tested, the forgetting (2026-12-11):** by the page script without the phone; on the phone by the program's own page code and the real `nmcli`, with a throwaway stored network: the joined one `in use` and still stored, the throwaway `forgot` and gone from the list, the box still joined. The same taps on the program before it left the page and removed nothing. Not yet by a finger.
- **Tested:** the pages and the taps without the phone, by a script that draws them with the phone's font and sends taps through the page logic. The joining itself on the phone, by the program's own code with a second network (2026-12-10): a name that is not there, `not found` after 3.3 s; a wrong passphrase, `not joined` after 13.3 s, nothing stored, the box back on its network; the right one, `joined` after 3.7 s (11.6 s with the look around) and stored; the same name typed again, still one entry; from one stored network to the other and back, 3.5 s each. By a finger on the pages: the name with its capital and the passphrase typed, `[ join ]`, joined and stored, the new network preferred. Not tested by finger: the tap on a stored network, and a wrong passphrase. A first try by finger, before the fresh look existed, ended in `not joined` at once, with no attempt in the system's log: the name was not in the radio's list at that moment, or not typed as it is written — which of the two is not known. The fresh look and the `not found` answer came from it.

### 7.10 Wi-Fi

No mainline driver exists for the MT6625L radio. MediaTek's own stack is used, in the form carried forward to kernel 6.0 for another chip (MT7623) in frank-w's Banana Pi tree. It is fetched once, on the Mac:

```bash
git clone --depth 1 -b 6.0-mt6625 https://github.com/frank-w/BPI-Router-Linux.git src/bpi-mt6625
```

`tools/mainline-kernel-build.sh` then runs `kernel-wifi/apply.py`, which copies the stack's folder `drivers/misc/mediatek` into the kernel tree, applies `kernel-wifi/stack-7.0.patch` and hooks the folder into the build. Everything is built in. The patch holds three kinds of change:

- the kernel interfaces that changed between 6.0 and 7.0 (timers, device classes, wake-up sources, the Wi-Fi configuration callbacks);
- the glue for the MT6735/MT6737 chip — power, clocks, resets, shared memory, interrupts — made from the MT7623 glue and the 3.18 vendor source;
- the fixes found on the phone, below.

User space is unchanged from Part A: the firmware in `/vendor/firmware`, `mtinit`, `mtdaemon`, the service `homemini-wifi` and the network stored by NetworkManager (6.12). A phone that was on Wi-Fi under 3.18 joins the same network under 7.0 with nothing typed.

What had to be found out:

- **The radio needs a cold start.** Kernel 7.0 powers every block on at its own start and keeps it on. After a reset alone the radio's chip number reads correctly (`0x321`), but its boot code never answers a command. The 3.18 log gave the hint: there the first read of the chip number returns zero, because the block starts unpowered. The glue therefore works the radio's power switch itself — off, then on, around the reset — and the `consys` node has no `power-domains` property.
- **The name of the link device.** The serial link to the radio (BTIF) has the compatible `mediatek,mtk-btif` in vendor trees, and kernel 7.0's own serial driver claims that name. The vendor link driver then starts without its device and the kernel dies 20 to 30 lines into its start. The node is called `mediatek,btif` here.
- **Memory for transfers.** Kernel stacks live in memory that may no longer be handed to the hardware (`rejecting DMA map of vmalloc memory`). Such buffers go through a copy in the driver's read and write paths.
- **Folders.** The stack looked for its files in Android's places; it now reads the firmware from `/vendor/firmware` and the calibration from `/data/nvram/APCFG/APRDEB/WIFI`, as the 3.18 driver does.
- **The interface name.** It is `wlan0`, as under 3.18; the stored network is bound to that name. The stack's switch code still looked the interface up under the Banana Pi's name and reported `Fail to get wlan0 net device` at every switch-off; it uses the real name now.
- **Switching off while connected.** The driver removed its interface while the kernel still counted it as connected, and the kernel printed a warning with a call trace at every shutdown (`net/wireless/core.c`). The driver reports the disconnection before the removal.
- **The link's power saving at shutdown.** 30 ms after the Wi-Fi function is switched off, the link to the radio sends the chip its sleep command. The service stops the radio daemon within those 30 ms; the daemon tells the kernel that it is ending, and from then on the kernel refuses everything the link wants to send (`WMT lats close,should not have tx request!`); six seconds later the wait for the chip's answer gives up (`Abnormal flag be set`). The link's power saving is now stopped first, sending blocked after.
- **Log levels.** The stack printed its progress at warning and error level. Those lines carry their proper level now. Two warnings remain at every start, `STP Not Ready, Dont do Sleep/Wakeup`: the stack's own start sequence asks for power saving twice before it declares its link ready.

Tried and found irrelevant: the radio's oscillator-enable bit, the `vrf18_0` supply (off under 3.18 too), the link's clock source, and the clock buffer (controlled by hardware).

Result on the phone: `wlan0` carries the phone's own MAC address; after a restart the stored network was joined 21 seconds after the service started, the clock was set from the time server, and the Mac logged in with SSH over Wi-Fi. 20 MB sent to the phone through SSH took 9 seconds. Only Wi-Fi is built; Bluetooth, GPS and FM radio of the same chip are not.

### 7.11 The other processor cores

The bootloader starts one core. A mainline kernel starts the others with the firmware's standard call (PSCI `CPU_ON`), and on this chip family that call does only half of the work: it notes where the core is to start, and leaves switching the core's power on to the kernel. The kernel then waits for a core that never comes; the first device tree simply left cores 1 to 3 out.

The 3.18 vendor kernel shows the cure in `mt_psci.c`: the call, then the core's power switch. `kernel-drivers/mt6735_smp.c` does the same for 7.0, as a start method named `mediatek,mt6735-smp` that cores 1 to 3 carry in the device tree. The power-on steps are those of the vendor's `spm_mtcmos_ctrl_cpu1` and its siblings; a switch that does not answer within 20 ms is reported and the core is left out. On arm64 the list of start methods is fixed in `arch/arm64/kernel/cpu_ops.c`, so `apply.py` adds one line there.

The mt6735-mainline project solves the same problem outside the kernel, with a small program run before Linux (`mt6735-smp-fix`, wrapped around the kernel by `zimage64`). That was not used here: it puts another tool into the start chain and changes the boot image.

Result: `smp: Brought up 1 node, 4 CPUs` on the first start, all at the same privilege level as core 0. Hashing 200 MB took 10 seconds on one core; four such jobs at once took 12 seconds. 
**Cores 1 to 3 can be switched off again** (`echo 0 > /sys/devices/system/cpu/cpu3/online`), core 0 never. The firmware's `CPU_OFF` parks the core; the kernel then waits for the core's idle flag and runs the vendor's power-off steps (`spm_mtcmos_ctrl_cpu1` with its state argument off). Tested: cores 3, 2 and 1 off and on again, no error. What it saves is in 7.16.

**Heat** is the subject of 7.12.

### 7.12 The chip's temperature

The chip has three temperature sensors — beside the processor cores, in the graphics part, in the modem part — and none per core. The 3.18 kernel reads them with about 34,000 lines of vendor code tied to its own speed control. Kernel 7.0 has a driver for the same sensor block in sister chips (`drivers/thermal/mediatek/auxadc_thermal.c`), and this chip fits it: the registers lie at the same offsets, and the factory calibration has the same layout and the same formula as in the vendor's `mtk_tc_D1.c`. `kernel-drivers/auxadc-thermal-mt6735.patch` adds:

- the chip's table: three banks with one sensor each (processor, graphics, modem), as in the vendor code;
- switching the sensors' buffer on, which the bootloader leaves off (`TS_CON1` bits 5:4);
- a corrected gain term in the formula. As shipped, the driver adds the stored gain value to 10000 directly; the vendor code first takes its distance from 512 and scales it by 10000/4096. With this phone's value (467) the shipped formula has a slope about 6 % too flat;
- one more reading for each bank, so that the three sensors can be seen apart.

In the device tree: the measuring converter's address (`adc@11001000`, used by the sensor block itself), the fuse block with the three calibration words at offset `0x19c`, the sensor block at `0x1100b000`, and four zones. `soc-thermal` is the hottest of the three and carries the limit: at 99 °C the kernel switches the phone off in an orderly way (the vendor kernel resets the chip at 117 °C; sister chips in this kernel have 100 to 125 °C). `cpu-thermal`, `gpu-thermal` and `modem-thermal` are the single sensors, read on demand. The first test ran with the limit out of reach: a wrong reading with a live limit would switch the phone off at every start.

```bash
ssh user@172.16.42.1 'for z in /sys/class/thermal/thermal_zone*; do echo "$(cat $z/type) $(cat $z/temp)"; done'
```

Measured, on the cable with charging on, in open air at room temperature:

| | Chip (hottest sensor) | Battery sensor |
|---|---|---|
| Idle | 55 °C | 41 °C |
| Four cores at full load, after 1 minute | 64.6 °C | 41.8 °C |
| after 5 minutes | 67.5 °C | 43.3 °C |
| One minute after the load ended | 58 °C | 43 °C |

The rise flattened: about 1 °C in the last two minutes. The battery sensor understates the chip by 14 to 24 °C.

**No slowing-down.** Nothing lowers the processor speed when the chip gets warm; the switch-off is the only guard. The measurement shows why that is enough for now: the bootloader leaves the processor clock at 819 MHz, a little over half of this chip's 1.45 GHz, kernel 7.0 never raises it, and at that speed full load stays 30 °C under the limit. Speed control would be needed to run faster, not to stay cool. What it would take: a switch for the processor clock in the chip's clock driver (the clock has to be parked on another source while its own is changed), a table of speeds and voltages from the vendor kernel, and a working read-back of the processor voltage — the regulator reported 600 mV, which was not true: the kernel's table for the power-management chip read the processor supply's voltage from the register of another supply (`drivers/regulator/mt6328-regulator.c`, `buck_vproc`: `MT6328_VPA_CON11` where `MT6328_VPROC_CON11` belongs). Read from the chip, the processor's register (`0x048a`) holds 0x58, 1.15 V; the other (`0x0666`) holds 0, which the table turned into 600 mV. A voltage set through the kernel would have gone to the wrong supply as well. `kernel-drivers/apply.py` corrects the entry, and beside it the memory supply's on-bit, which was read from `0x04ae` where the vendor's code has it in `0x0a40`. Since then (2026-12-11) the kernel reports `vproc` 1150000 µV and `vsram` enabled, with the chip's registers the same before and after. Still open: the kernel counts the memory supply's voltage from 700 mV and the vendor's code from 600 mV, 1.35 V against 1.25 V for the same register value; no measurement decides it. Since 2026-12-11 the speed does drop while the box waits (7.16); that is another matter than heat, and under load the cores run at the same 819 MHz.

With the cable in, a switch-off ends in a restart (7.6a).

### 7.13 The clock

The phone's clock chip is a part of the power-management chip (MT6328), at address `0x4000` there, with the register layout of its relative MT6323. Kernel 7.0's driver for that family (`rtc-mt6397`) serves it once the chip is described: a sub-device in the core driver's list, a node in the device tree, and the driver built in, because no modules are installed.

- **The year.** The phone's own software — bootloader, 3.18, Android — keeps the year as a count from 1968. The kernel's driver lost that offset in a rework and read the register raw, so 2026 came out as 2086; this is a known fault of the driver, with fixes posted to the kernel lists and not merged. `kernel-drivers/rtc-mt6397-year-1968.patch` restores the offset on the read, write and alarm paths. All of the phone's software agrees on the date again.
- **The time service runs on postmarketOS's own settings.** With the chip, the time at start is less than a second off, and for so small an error the time service's rule there (`makestep 1 -1`) is to speed the clock up or slow it down, by up to 8 %. While the kernel fed the hardware watchdog with no reserve, a slowed clock stopped the phone (rule 16); that is easily taken for a fault of the kernel's clock and answered with two limits on the time service (`makestep 0.1 -1`, `maxslewrate 500`). With the watchdog cured such limits have no purpose: the time service runs on its stock settings, `/etc/chrony/chrony.conf`. On a kernel without the watchdog's cure the stop is reproduced without any clock chip, and only without the watchdog service: `busybox adjtimex -t 9900` on a running system (`-t 10100`, a faster clock, does nothing).
- **The chip's interrupt, and no `hwclock` service.** The kernel's list for this power-management chip counted its interrupts without gaps and gave the clock number 8; the chip uses bit 9 of its first interrupt register and has no bit 8 (the vendor's `upmu_hw.h`). The kernel switched on a bit that does not exist: with an alarm armed, register `0x2ac` read 0x0003 (the two keys), the clock block raised its own flag (`0x4002` = 1) and nothing travelled on. `kernel-drivers/apply.py` puts the chip's real numbers into the list: the register reads 0x0203, an alarm set six seconds ahead is counted on both interrupt lines, and `hwclock -r` answers in a third of a second. Before that, the service that copies the time at start and stop waited for a clock tick that never came, and every start took eleven seconds longer. The service stays out of the start all the same: the kernel reads the chip by itself at 0.25 seconds and writes it every eleven minutes while the time service holds the time.

Tested: a start after an unclean restart, a start with a wrong date in the chip, and a clock pushed half a second off by hand; each ran on without a freeze, and the time was right. Without the limits, the clock pushed half a second ahead: the time service slowed it by 1.7 % (`tick` 9826) and then 0.7 %, more than what stopped the phone before, and the phone ran on.

### 7.14 Hardening, and what the box does by itself

All of this is in the device package and applies to both kernels unless said otherwise.

- **SSH.** Root cannot log in, only `user` is admitted, three tries per connection (`/etc/ssh/sshd_config.d/60-homemini.conf`). `docs/ACCESS.md` describes reaching the box without the set-up Mac.
- **Firewall (7.0).** The 7.0 kernel is built with firewall support and IPv6. `/etc/nftables.d/05_homemini.nft` admits SSH and the box's name service from private network addresses and from the cable, and ping; nothing else, and the box passes nothing on.
- **Early boot.** No root shell without a password. The initramfs carries a helper for device names and the kernel's list of built-in drivers (`/usr/share/mkinitfs/files/30-homemini.files`), which removes two complaints at every start.
- **Services.** Those with nothing to do on this box are switched off at installation: swap, backlight, radio switch, sleep inhibitor, five of the six login prompts on the screen, and `hwclock` (7.13).
- **The start partition is checked.** `/boot` is ext2, without a journal, and the mount table said it was never to be checked; after every hard reset the kernel warned of an unchecked filesystem. Its check number is 2 now, so the system checks it before mounting, in about a second.
- **Log files are limited.** `logrotate` is installed with the package and run once a day by cron: weekly, four old copies, compressed. Rules for the service log, the button log and the time service come from their own packages; `/etc/logrotate.d/homemini` adds the radio daemon's log and the package log. The system log limits itself (8 MB).
- **The hardware watchdog (7.0).** The bootloader leaves it running in two stages: a warning interrupt after the set time, the reset after the same time again. The kernel's driver, given the interrupt, halves the time and leaves no reserve for its own feeding (rule 16). Here the interrupt is removed from the device tree, and an edit of the driver (`kernel-drivers/apply.py`) makes it set a one-stage mode when it takes the running watchdog over: 10 seconds while the kernel feeds every 5, read from the registers (`0x10212000`: mode 0x15, time 0x5000). The warning interrupt was never the kernel's to handle: it belongs to the firmware under the kernel. With the driver having requested it, the interrupt controller still showed it as not enabled, without priority and without target (`0x10221000`, interrupt 160; the keypad's beside it: enabled, priority 0xa0, core 0); sent to core 3 with a sign of life on core 1, it was never counted and the whole phone stopped at once. The vendor's kernel treats it as the one secure interrupt and registers a routine with the firmware for it (`aee/common/wdt-atf.c`); this kernel registers none.
- **A hung user space restarts the box (7.0).** The hardware timer that restarts the phone is reset by the kernel itself, so it only caught a frozen kernel. The base system's `watchdog` service is switched on (`/etc/conf.d/watchdog`: `/dev/watchdog`, a reset every 10 seconds, the timer at 30; `boot` runlevel): when every program stands still, the resets stop and the phone restarts. Tested by stopping every program (`kill -STOP -1`): without the service the phone stood frozen for the whole 45 seconds, with it the next kernel was running 33 seconds after the freeze began. It does not notice one service failing while the rest runs, nor one processor core hanging while the others run: when a register file of a powered-down block was read, core 0 stood still for about nine minutes (the kernel's own lines: `rcu_sched detected stalls on CPUs/tasks: 0-...`), the service on another core fed on, and the phone had lost its network. For that case the device package sets `kernel.panic_on_rcu_stall = 1` (`/etc/sysctl.d/60-homemini.conf`): the kernel reports a core that does not answer after 21 seconds, and with this setting it then stops altogether, the feeding ends and the watchdog restarts the phone. Tested with the same read: the report at 22 seconds, `Kernel panic - not syncing: RCU Stall` at 42, the next kernel started 59 seconds after the read began and no service failed; without the setting the phone stood for eight minutes until the power button was held. And from the service's stop at a shutdown onwards nothing watches. Under the 3.18 kernel there is no `/dev/watchdog`; the service fails there and says so.
- **Updates** are applied by hand only: `sudo apk upgrade` on the box, then a restart test. The 7.0 kernel gets fixes only by a rebuild. Last round: 2026-12-09, 51 packages; the update rebuilds the files in `/boot` but leaves the kernel's partition alone (checksum compared).
- **The radio sleeps between the router's beacons (7.0).** `wifi.powersave=3` among NetworkManager's connection defaults (`/etc/NetworkManager/conf.d/`, from the device package): 33 mA less (7.16). No soak test with it yet.

### 7.15 Reading the logs of a start and of a shutdown

Every warning and error line of the kernel at a start and at a shutdown was traced to its cause. What remains at a start are four lines, two of the USB controller's driver (the same on every board with it) and two of the Wi-Fi stack's own start order (7.10); at a shutdown, none. Four things outside the kernel's log are traced to their causes, none being this project's; the first is cured on the box, the other two are left:

- **Each shutdown stands three times in `/var/log/rc.log`, and the output of the first start stage (sysinit, with the result of the filesystem check) never.** At a shutdown the service manager's logger appends its temporary log to the real one and, for this stage, keeps it; the shutdown service `savecache` then stores it in `/var/cache/rc/`. At the next start the first stage's start script copies that folder back over the temporary log (`cp` here replaces the file instead of writing into it), so the logger of that stage goes on writing into a file without a name, and what it appends at its end is the old shutdown section. The next stage's logger appends it once more. After a hard restart the stored section comes back the same way, twice. Proven by removing the stored copy and restarting without a shutdown: no old section appeared, and the first stage's output was in the log for the first time. Cured by a service of the device package in the shutdown stage (`homemini-rclog`, ordered before `savecache`), which removes the temporary log so that nothing is stored. Since then a shutdown stands once in the log and the first stage's output is there; that output stands twice, because the logger keeps its file after that stage too. OpenRC's tracker has the symptom as issue 1038, "Duplicate logging for boot log?" (opened July 2026, closed that November without a change, no cause named); the three pieces — the logger keeping its file after these two stages, `savecache` storing `rc.log`, the start script copying the stored folder back — stand unchanged in its current source (read 2026-12-07).
- **`pam_openrc ... Call to flock failed: Resource temporarily unavailable` at some SSH logins.** At a user's first login and last logout the login module starts or stops that user's own service session and guards this with a lock it does not wait for. A second login or logout arriving within that half second fails to get the lock, writes the line and is not counted; the login itself goes through. Not reported to OpenRC in this form; its issue 1079 shows the same line from another cause (locks left by killed processes), which was fixed. It happens when connections follow each other at once, as this project's scripts make them.
- **`[mtinit][inf] failed to power on external chip`.** The radio launcher first asks the driver to power an external radio chip; the driver refuses, because this radio is inside the processor (kernel line `combo chip is not supported`), and the launcher takes the built-in way. Information level, by design.
- **`Error: swap is the name of a real and virtual service.`** Printed whenever the service manager rebuilds its dependency tree (`rc-update -u`, or a package that brings a service). OpenRC ships a service called `swap`, and postmarketOS's `postmarketos-zram-swap` declares that it provides `swap`: one name, a real service and a provided one. Neither is started on this box. Both files belong to other packages. OpenRC treats the pair as a mistake of the packages, not of its own (its issue 566: a real service and a provided name are not to be mixed), so the remedy lies with postmarketOS's zram package; whether that is reported there was not checked.

- **A start:** `dmesg -l warn,err` for the kernel, `/var/log/rc.log` for the services (the service log is switched on in `/etc/rc.conf`), `rc-status -a` for their state.
- **A shutdown:** the kernel's lines are in the console memory after the next start (`/sys/fs/pstore/console-ramoops-0`); a line written to `/dev/kmsg` beforehand marks where the shutdown begins. The stopping of the services is in `/var/log/rc.log`. After a real power cut the console memory is empty; the kernel's lines of that run are still in the system log, up to the moment the log service stopped: `logread -b -1 -n 0` (`-b list` shows the runs).

### 7.16 What the box draws

Measured on 2026-12-08 as described in 7.7: idle, Wi-Fi joined, four cores, from the battery at about 3.6 V. The figures of one run compare well; between runs the same state differed by up to 15 mA.

| State | Draw |
|---|---|
| before any saving, as started | 312 mA |
| the screen repainter stopped | 268 mA |
| and the radio's power saving on | 235 mA |
| as started with both of the above set | 244 mA |
| and the screen asleep, by a script from outside the kernel that also stopped the clock source, two runs | 155 and 167 mA |
| with the screen-sleep driver, the light off: awake | 240 mA |
| the same, asleep through the kernel's switch (7.8): by hand twice, and by the status program after a restart | 176, 172 and 177 mA |

**The cores' supply at 1.10 V (2026-12-11).** The bootloader leaves the cores at 819 MHz and 1.15 V; the vendor's table for this chip grade (`mt_cpufreq.c`, "37T: 1.45G", the phone's fuse code 0x42 from its 3.18 log) gives 1.10 V for that speed. The device tree asks for 1.10 V, and the kernel sets it at 0.22 s (`vproc: Bringing 1150000uV into 1100000-1100000uV`), once its regulator table reads the right register (7.12). The power-management chip reports the voltage it applies (`0x0490`): 0x50 after it, 0x58 before.

| Setting, in turns on one settled run, four rounds of 25 s each | Mean draw | Lowest reading |
|---|---|---|
| 1.15 V, as the bootloader leaves it | 161.5 mA | 147 to 149 mA |
| cores at 1.10 V | 151.0 mA | 136 to 138 mA |
| cores at 1.10 V and their memory's supply 0.05 V lower too | 153.4 mA | 136 to 138 mA |

About 10 mA, some 6 %, at the same speed. The memory's supply gains nothing measurable and is left at the bootloader's value; it does not follow the cores' by itself (one step down on the cores' register, and the memory's applied value stood). After a restart with the lasting image: 152.4 mA over four rounds, lowest readings 138 to 139 mA. The turns were made with a test kernel whose power-chip registers can be written (the regmap debug file, one `#define`; not kept); a run begun a minute after a start drifts by 15 mA while the box settles, so the figures above are from a box eight minutes up. That day's 161.5 mA at 1.15 V stands against the 177 mA of 2026-12-08 in the table above: another day, another network, and the touch chip unpowered in the dark; the two are not one series.

**Slower and lower, by hand (2026-12-11, not applied).** The processor clock's divider (`0x10000008`, low five bits: 8 full, 10 half, 11 a quarter, the vendor's codes) is switched on the running box, as the vendor's code does; a fixed loop took 285, 574 and 1150 ms at the three settings and 285 ms again when put back. The voltages are the vendor's table's for the next speed above; the memory's supply is moved with the cores', 16 register steps above them as the bootloader leaves it. Up: memory, cores, then speed. Down: speed, cores, then memory.

| Setting, in turns on one settled run, four rounds of 25 s each | Mean draw | Lowest reading |
|---|---|---|
| 819 MHz at 1.10 V, the box's setting | 155.1 mA | 136 to 140 mA |
| 205 MHz at 1.10 V: the speed alone | 142.2 mA | 128 to 131 mA |
| 409 MHz at 1.00 V | 127.8 mA | 115 to 116 mA |
| 205 MHz at 0.95 V | 122.0 mA | 107 to 109 mA |

A waiting box at 205 MHz and 0.95 V draws 33 mA less than at its present setting, a fifth; at 409 MHz and 1.00 V, 27 mA less. The speed alone gave 13 mA here, where the single runs of 2026-12-08 below showed nothing: those were one run a setting, with up to 15 mA between runs, and these are turns within one run. The driver below makes it the box's own behaviour.

**The processor slows down while the box waits (2026-12-11).** `kernel-drivers/mt6735_cpufreq.c` gives the kernel three steps — 819 MHz at 1.10 V, 409.5 MHz at 1.00 V, 204.75 MHz at 0.95 V — and the kernel's own governor (`schedutil`) picks one from the load: up to about a fifth busy the lowest, up to about two fifths the middle one. Under `/sys/devices/system/cpu/cpu0/cpufreq/`: `scaling_cur_freq`, `scaling_available_frequencies`, `stats/time_in_state`.

- **Why a driver of its own.** The kernel's MediaTek speed driver retunes the clock's source and wants a parking switch this chip's clock driver lacks, and it reckons the memory supply in volts, on the scale that is in doubt (7.12). This one switches the divider only (register `0x08` of the block at `0x10000000`, `infracfg` in the kernel's device tree), as the vendor's code does on running cores, and asks for the register values that were measured.
- **Order.** Up: the memory's supply, the cores' supply, then the speed. Down: the speed first. The supplies move one step of the table at a time, so that the memory's stays within the vendor's 200 mV of the cores'; it is kept 16 register steps above them at every step (at its start the driver brings it there from the bootloader's 24). A change that fails half-way leaves more voltage than the speed needs, never less.
- **Device tree:** `proc-supply` and `sram-supply` in `cpu0`, and `vproc` allowed between 0.95 and 1.10 V.
- **Restart.** At an orderly restart or power-off the kernel returns the cores to the fastest step first. After a hard reset the bootloader sets 1.15 V itself: `vproc: Bringing 1150000uV into 1100000-1100000uV` stands at every start.

| Test on the phone | Result |
|---|---|
| each step held still (governor `userspace`), seven changes, jumps over the middle step among them | the divider, the chip's applied values and a fixed loop agree every time: full, 0x50 and 0x60, 287 ms; half, 0x40 and 0x50, 575 ms; a quarter, 0x38 and 0x48, 1159 ms |
| left alone for a minute | 99.4 % of the time at the lowest step, 20 changes |
| four busy jobs | 819 MHz while they run, the lowest step again after them; a fixed loop begun at rest takes 339 ms against 287 ms at full speed |
| ten minutes of load by turns (one to four busy jobs for 12 s, 8 s of rest), a 1 MB write with `fsync` each round | 30 rounds, 240 changes, no stalled core, no storage error, no line from the driver |
| the draw, box 13 minutes up, dark, charging paused, four rounds of 25 s | 129.5 mA (127.7 to 131.6), 98.7 % of the time at the lowest step |
| orderly restart with the lowest step held | back in 41 s, no error in the shutdown's kernel lines |
| everything frozen (`kill -STOP -1`) with the lowest step held, so that the hardware watchdog resets the box at 0.95 V | back by itself, 1.15 V found and 1.10 V set at the start, no service crashed, Wi-Fi joined |

Against that day's other figures: 161.5 mA as the bootloader leaves it, 152.4 mA with the cores at 1.10 V, 122 mA with the lowest step held by hand. The 7 mA between holding and governing are the short climbs when small chores wake the box. Not tested: days of running; a closed or warm place; what the climb's 50 ms mean to a service. Under full load the speed and the heat are as before (7.12).

**One core against four, under the speed driver (2026-12-11, not applied).** Cores 1 to 3 switched off and on again in turns (`/sys/devices/system/cpu/cpuN/online`; a core that is off has its power cut by the start method, 7.11), dark and settled, charging paused, four rounds of 25 s each:

| Setting | Mean draw | Lowest reading |
|---|---|---|
| four cores | 125.4 mA (119.1 to 135.9) | 107 to 109 mA |
| one core | 108.9 mA (104.6 to 114.1) | 94 to 95 mA |

About 16 mA, an eighth, for three quarters of the box's strength under load. The 31 mA of 2026-12-08 below were measured at full speed and 1.15 V and no longer hold.

**Waiting cores are not powered off, and the firmware's way to it hangs the box (2026-12-11).** The kernel has no idle driver here (`/sys/devices/system/cpu/cpuidle/current_driver`: `none`): a waiting core stops its clock and keeps its power. The stock device tree names two deeper states for the firmware's `CPU_SUSPEND` call (a core: parameter `0x10000`, 600 µs in and out; all cores: `0x1010000`). A trial kernel was given the first of them for all four cores, with one line changed so that the kernel's driver for such states accepts cores started by this project's method. It fell silent 0.47 s into its start, without a message, and restarted in a loop; the flash tool wrote the known-good image back. The vendor's kernel does not use these states either: its own idle driver (`cpuidle-mt6735.c`) reaches the deep states through the chip's power controller and that controller's firmware program, and only with one core left running. Nothing of that exists for 7.0. The 16 mA above are the most that powering waiting cores off could gain.

Measured, and not applied; each is a choice:

| Trial | Draw |
|---|---|
| cores running: 4, 3, 2, 1 (at full speed and 1.15 V; overtaken, see above) | 240, 230, 213, 209 mA |
| 819 MHz at 1.15 V (as started) | 248 mA |
| 409 MHz at 1.15 V | 244 mA |
| 205 MHz at 1.15 V | 263 mA |
| 205 MHz at 1.05 V | 236 mA |
| 205 MHz at 0.95 V | 225 mA |
| 409 MHz at 0.95 V | 219 mA |
| 409 MHz at 0.95 V, one core | 201 mA |

- **In these single runs a slower clock alone saved nothing**; the turns of 2026-12-11 above found 13 mA for it, and are the better measurement. The lower processor voltage saves about 27 mA, and the vendor's table allows it only at reduced speed (0.95 V up to 299 MHz, 1.00 V up to 442 MHz, 1.05 V up to 598 MHz, 1.10 V at 819 MHz; the bootloader's 1.15 V is the table's value for 1040 MHz).
- The speed and voltage were set by hand: the clock divider at `0x10000008`, and the supply in the power-management chip through a test kernel that allows writing its registers (not kept). The memory supply of the cores follows by hand too, 100 mV above the processor's. At that time the kernel had no driver that changed either while running; since 2026-12-11 it has one (above).
- **On the battery:** 14 h 36 min from a full charge (4.10 V) to the switch-off at 3.40 V, idle, the screen asleep (2026-12-08). The earlier run, not from a full charge and at 312 mA, lasted 8 h 47 min. For the last 11.5 hours of the new run the box was away from its Wi-Fi network and searching; what that costs against resting on a known network is not measured.
- Not measured: the graphics block, powered though unused, and the modem's supplies that are on.

## 8. Symptoms, causes, fixes

| Symptom | Cause | Fix |
|---|---|---|
| mtkclient prints `Handshake failed, retrying...` forever | raw USB without root, or a port that already did the start sequence | `--serialport`, and the patch with `MTK_BROM_SYNCED=1` |
| `EMI Config not accepted` or silence after `Sending dram info` | boot-ROM mode: no RAM settings available | preloader mode instead (rule 2) |
| `Error on sending brom stage 2` | 20 ms read timeout on the serial transport | the patch with `MTK_SERIAL_TIMEOUT=3` |
| `Device not configured` during a session | the start was by the power button, or the button was pressed during the session | rule 1: cable out, cable in, no button, the same command again |
| The catcher reports boot-ROM mode | volume key held, or a reset from preloader download mode | nothing: it is left alone and falls through to the preloader |
| The catcher reports `CAUGHT` but mtkclient then hangs | it answered the serial port of the phone's running Linux, whose terminal echoes | fixed: the catcher skips USB ids `18d1:d001` and `0525:a4aa` |
| Kernel 3.18 build: `aarch64-linux-android-ld: not found` | `CONFIG_CROSS_COMPILE` from the stock config | `make-config.sh` |
| Kernel 3.18 build: `'asus_flash_lock' undeclared`, `'MAX_RPMB_REQUEST_SIZE' undeclared` | the E281L defconfig stub | `make-config.sh`, Kconfig patch |
| Kernel 3.18 link: undefined reference to `tp_lcm_name` | variable missing from the source | touch-driver patch |
| pmbootstrap: `Can't find all programs ... kpartx` | missing in the container | `multipath-tools`, already in the Dockerfile |
| pmbootstrap: `File did not appear: /dev/loop0p2` | container without the VM's `/dev` | `-v /dev:/dev`, already in `run.sh` |
| pmbootstrap: `Invalid compression format 'xz'` | only `zstd`, `lz4`, `lzma`, `gzip`, `none` exist | `gzip` |
| `tools/pmb/build.sh` stops at `cp: ... omitting directory` | a folder inside the package folder, such as `__pycache__` | the folder is removed |
| ASUS logo forever, no penguins, phone restarts about every 45 s | `bootopt=` not first on the command line | rule 5 |
| 3.18: penguins, USB device appears, restart about 20 s later, in a loop | kernel panic in the loop driver | rule 8 |
| 3.18: penguins, stable, serial shell shows `postmarketOS debug shell` | root filesystem not mountable: `mount: ... Invalid argument` in `/pmOS_init.log` | rule 9 |
| `18d1:d001` on USB but no network interface on the Mac | RNDIS, under 3.18 | rule 11 |
| Commands over an early serial shell are swallowed or garbled | two shells share the port | `serial-cmd.py` retries each command until it is answered |
| 3.18: phone shows on USB as `0e8d:20ff`, no serial port, although Linux is running | started by plugging in the charger, kernel without the charger-start patch | the patch (6.7); to get out once without it: cable out, wait for the shutdown, cable in with the catcher running |
| `homemini-wifi` fails with `write error: I/O error` | Wi-Fi switched on before the chip had its patch | the service waits and retries; by hand: `echo 1 > /dev/wmtWifi` again a few seconds later |
| 3.18: screen black after the boot penguins although a console runs | text drawn black on black | `fix-mtkfb-console-palette.patch` (6.7) |
| 3.18: picture blinks every two seconds | panel self-check fails and resets the panel | `esd_check:0`, done by `homemini-matrix` (6.13) |
| 3.18: battery voltage falls on a computer's USB port, `capacity` says 60 | input limit at 100 mA; the percentage is fake | rules 12 and 13 |
| 7.0: restart loop every 20 s, nothing on USB, no log | the kernel dies early; without the `ramoops` sizes it leaves no trace | 7.2, then the log is read as in section 9 |
| 7.0: log ends shortly after `clk: Disabling unused clocks` | the kernel switched off the display's bus clock and then read a multimedia register | the picture's clocks in the device tree (7.3) |
| 7.0: phone runs, screen dark after `clk: Disabling unused clocks` | the memory mapper's clock was switched off; the display finishes no frame | `m4u` among the picture's clocks (7.3) |
| 7.0: everything freezes a minute or two after start, no message, watchdog restart | without the watchdog's cure: the kernel fed the hardware watchdog with no reserve and the time service slowed the clock | rule 16; cured in this tree |
| 7.0: the date is 60 years ahead | the clock driver reads the year register without the 1968 offset | `rtc-mt6397-year-1968.patch` (7.13) |
| 7.0: the start takes eleven seconds longer; `hwclock: select() to /dev/rtc to wait for clock tick timed out` | without the fix in `kernel-drivers/apply.py`: the clock chip's interrupt never arrived, a wrong number in the kernel's list (7.13) | cured in this tree; the `hwclock` service is not started either way (7.13) |
| 7.0: `poweroff` with the cable in: `BUG: scheduling while atomic`, `Unable to power off system`, two minutes of nothing | the chip keeps the power on while a charger is plugged in, and the driver gave up | the driver restarts the phone instead (7.6a) |
| 7.0: `WARNING: net/wireless/core.c` with a call trace at every shutdown | the Wi-Fi driver removed a connected interface | 7.10 |
| 7.0: `WMT lats close,should not have tx request!` and `Abnormal flag be set` at shutdown | the radio daemon was stopped 30 ms before the link's sleep command | 7.10 |
| `EXT2-fs (mmcblk0p23): warning: mounting unchecked fs` after a hard reset | the mount table forbade the check of `/boot` | check number 2 (7.14) |
| A new service's `before`/`after` is ignored; `/run/openrc/deptree` carries a date in the future | the service manager's dependency tree was built at a start whose clock chip held a future date (here 2030, set for a test of the time service), counts as newer than every service file and is never rebuilt, although the clock itself was corrected minutes later; `savecache` carries it across restarts | `rc-update -u` once, and the stored copies in `/var/cache/rc/` removed |
| 7.0: the volume buttons do nothing, no input device knows them | the keypad block is not in the device tree | 7.9 |
| 7.0: a processor stalls while `/sys/kernel/debug/clk/clk_summary` is read | registers of blocks whose clocks are off | rule 17 |
| `tools/pmb/build.sh` ends without a word and without a package | a folder (a Python cache) among the package's files stops its copy step | the folder is removed |
| 7.0: an option on the command line has no effect | it lies beyond the first 100 characters | rule 6 |
| 7.0: USB device disappears 30 s after start | `vusb33: disabling` | rule 15 |
| 7.0: the cable's network is deaf after `usb0` was taken down and up on the phone | the Mac did not get its address again and gave itself one | the phone's USB side is re-attached (the gadget's `UDC` file emptied and written again) |
| 7.0: after a restart the phone does not answer on the cable's address although it is on USB with its serial port; `mainline-flash.sh` says `no answer`, then `NOT RESTORED: the catcher wrote nothing` | seen at two starts and one re-attachment within half an hour: the Mac gave the phone's network function no interface (no new `en` device on the Mac, no carrier on the phone's `usb0`). The Mac's screen was locked then; unlocking alone changed nothing, and a re-attachment with the Mac unlocked brought the network up at once, twice. A locked macOS takes no newly attached USB network | the phone is up: with the Mac unlocked its USB side is re-attached from the phone (the gadget's `UDC` file emptied and written again, over the serial port or Wi-Fi). Since 2026-12-09 the tool asks over Wi-Fi too and no longer takes such a start for a dead one, as long as the box is on a Wi-Fi network the Mac reaches |
| 7.0: the screen is asleep and its light switched off, yet the glass glows and the draw is some 260 mA too high | in an earlier screen driver: the light's "off" had not landed when the picture was stopped | cured in this tree (7.8) |
| 7.0: `current_now` cannot be read (timed out), from 30 s after start | `vaud28: disabling`: the gauge's supply is off | rule 15 |
| 7.0: `msdc_request_timeout: aborting cmd=25`, then `rcu_sched detected stalls` and a restart, after the screen's registers were touched | a register of the picture block read with its clock off; the core hangs with a storage write on it | rule 18 |
| 7.0: battery voltage reads 5399835 | `vaux18: disabling`: the converter's supply is off, full scale is read | rule 15 |
| 7.0, ready-built kernel: `UDC core: g1: couldn't find an available UDC or it's busy` | `g_cdc` holds the port | its serial port is used (7.4), or the own kernel without it (7.5) |
| 7.0: the processor's supply `vproc` reads 600 mV, its memory's supply `vsram` reads as disabled | two wrong registers in the kernel's regulator table for the power-management chip | corrected by `kernel-drivers/apply.py` (7.12) |
| `tools/mainline-kernel-build.sh` ends at once, with no kernel and no error | an apostrophe inside the script's single-quoted part, a comment's included | no apostrophes there |
| 7.0: an idle state added to the device tree for the firmware's `CPU_SUSPEND`: the kernel falls silent half a second into its start | the firmware's call does not come back on this phone | no `idle-states` in the device tree (7.16) |
| 7.0: charger reports state 11 and `Not charging` after start | interrupt flags pending | the driver reads them (7.6) |
| 7.0: cable pulled and plugged in again on a running phone: `Full` at about 3.6 V, the battery's current negative, the box empties with the cable in | the charger chip lost its settings with the cable; an earlier form of this driver wrote them at start only | the driver as it is here (7.6); with an older build a restart, or by hand `echo 4100000 > constant_charge_voltage; echo 1000000 > input_current_limit` |
| 7.0: screen lit but black | the display block was reset by the kernel's power-on sequence | display domain deleted from the device tree (7.8) |
| 7.0: half-block characters on the console show as `##` | the console font loader does not map them | text is drawn into the framebuffer instead (7.9) |
| 7.0 with the Wi-Fi stack: the start hangs after 20 to 30 lines, in a loop | the kernel's own serial driver took the link device, the vendor link driver ran without one | compatible `mediatek,btif` (7.10) |
| 7.0: the radio's chip number reads `0x321`, then every command to it times out | the radio block was never switched off: no cold start | the glue switches its power off and on (7.10) |
| 7.0: `rejecting DMA map of vmalloc memory` when Wi-Fi is switched on | a buffer on a kernel stack handed to the hardware | the copy in the driver's read and write paths (7.10) |
| 7.0: the phone freezes while registers are read | `/sys/kernel/debug/regmap/*/registers` of a block that is powered down | only the power-management chip's file there is read (`/sys/kernel/debug/regmap/10001000.pwrap/registers`), never a loop over the folder; other blocks through `tools/regdump.py`, one known-powered block at a time. One core hangs and the others run on, so the watchdog is fed and sees nothing; with the device package's setting the kernel stops when it finds the hung core, and the phone restarts within a minute (7.14). Before that: a 10-second press of the power button |
| Wi-Fi tests give the same failure whatever is changed | the stack's worker thread is stuck after the first failed attempt | a restart before every test |

## 9. Debugging without a serial cable

**The 3.18 kernel's own panic log.** After a panic the kernel stores its log in the `expdb` partition (MediaTek "ipanic"). The partition is read on the next restart and unscrambled; every 32-bit word is XORed with `0xaabbccdd`, and the kernel log entry starts at offset `0xc00`:

```bash
sh tools/mtk-run.sh "r expdb $PWD/backup/expdb.bin;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209" mtk-expdb
```

```python
import struct
b = open("backup/expdb.bin", "rb").read()
assert struct.unpack_from("<I", b, 0)[0] == 0xAEE0DEAD, "no panic dump present"
used, = struct.unpack_from("<I", b, 0x88 - 32 + 12)   # 'used' field of the SYS_KERNEL_LOG entry
raw = b[0xC00:0xC00 + (used + 3) // 4 * 4]
log = b"".join(struct.pack("<I", w ^ 0xAABBCCDD) for (w,) in struct.iter_unpack("<I", raw))[:used]
open("backup/panic-kernel.log", "wb").write(log)
```

A phone in a panic loop restarts by itself, so the catcher takes it with nobody touching it.

**The 7.0 kernel's console, read by 3.18.** With the `ramoops` node of 7.2, a 7.0 kernel that dies leaves its whole console log in memory that survives the restart. After the 3.18 boot image is back:

```bash
ssh -t user@<address> 'sudo cat /sys/fs/pstore/console-ramoops' > backup/mainline/console.txt
```

`tools/mainline-probe-run.sh` does this by itself. `ignore_loglevel` on the command line makes the log complete. A running 7.0 system shows the console of the start before it the same way, in `/sys/fs/pstore/console-ramoops-0`; the kernel version line at its top tells which start it was.

**What the kernel switched off.** With `tp_printk trace_event=clk:clk_disable` on the command line the kernel prints every clock it switches off, and the console memory keeps the lines of a start that died of it (7.3).

**Is the picture alive.** The display's read block answers that without eyes: its interrupt status at `0x14008004` is cleared and read again a fifth of a second later. `0x26` means frames are started and finished; `0x02`, started only.

**The box's name gives the cable's address while the cable is in.** `homemini.local` is announced on both networks by the box's own account, and the Mac takes the cable's; over Wi-Fi its answers do not reach the Mac (section 11). A test meant to run over Wi-Fi needs the Wi-Fi address itself, or it stops at the moment the cable is pulled.

**Splitting kernel faults from userspace faults.** Test boot images are built by swapping parts: our kernel with the stock ramdisk, the stock kernel with our initramfs. `tools/mkboot.py` does the packing. With our 3.18 kernel and the stock ramdisk the phone shows the penguins and appears on USB as `0e8d:2008`; that proves the kernel.

**Hardware registers.** Under 7.0, `/dev/mem` can be mapped by root, which is how the display's state was read (7.8). `tools/regdump.py BASE:SIZE` on the phone prints a range word by word, and `-w ADDRESS VALUE` writes one word. Registers of a block that is powered down read zero, or freeze the phone (section 8). The same ranges read under 3.18 (a kernel built with `CONFIG_DEVMEM`) and compared side by side showed what 7.0 leaves different.

**The screen without eyes.** `/dev/fb0` is read and converted on the Mac: 2944 bytes a line under 3.18 (red first), 2880 under 7.0 (blue first).

**What does not work:** reading the 3.18 kernel log out of RAM after a watchdog reset. The memory at `0x43f00000` holds only noise then.

## 10. Return to stock

The stock `boot` and `system` are written back from `backup/stock/` the same way as in 6.10:

```bash
S="$PWD/backup/stock"; sh tools/mtk-run.sh "w boot,system $S/boot.bin,$S/system.bin;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209" mtk-restore
```

*Not verified.* `userdata` was not saved (it is encrypted and holds user data only); Android would have to recreate it by a factory reset from its recovery.

## 11. Open items

Both kernels:

- What the screen's light costs has not been measured; the rest of the box's draw is in 7.16.
- Reading the preloader partition (`boot1` area of the eMMC) was not done. Nothing in this procedure writes there.
- This text has not been replayed from a clean start.

3.18:

- No firewall: `nftables` does not start.
- Wi-Fi: the 48-hour soak test, a large transfer with checksums and the router-restart test are not done. The name `homemini.local` (avahi is enabled) was not seen answering from the Mac.
- The charge cannot be capped: the kernel rewrites the charger's target voltage every ten seconds. A cap needs a kernel patch.
- `postmarketos-zram-swap` does not start.
- The load average of about 7 is not real load: vendor kernel threads sleep in uninterruptible state, which Linux counts; the processors are idle.

7.0:

- Wi-Fi: no soak test, no large transfer with checksums, no router-restart test. Whether `vtcxo_1` has to stay on is not proven. Bluetooth, GPS and FM radio are not built.
- The watchdog's warning interrupt belongs to the firmware (7.14). What the firmware does with it was not read, its code not being at hand; the interrupt is no longer used.
- Power-off with the cable in is a restart.
- Whether the link to the radio really sleeps between transfers is not measured.
- That cron starts the log rotation by itself was seen on 2026-12-09 at 02:00 UTC (its status file rewritten); a rotation itself has not come due yet, the first being expected on 2026-12-14.
- A network the box has not stored is typed on its glass (7.9a); until then, carried elsewhere, it joins nothing and is reached by the cable only. The joined network cannot be removed from the glass.
- The service log shows the first start stage's output twice (7.15).
- The processor never runs faster than the bootloader's 819 MHz, and nothing slows it down when it is hot: the only guard against heat is the switch-off at 99 °C (7.12). Not measured in a closed or warm place. The speed driver (7.16) has run for an hour, not for days. One core instead of four saves 16 mA (7.16) and is not applied. Waiting cores keep their power: the firmware's idle states hang the box (7.16).
- No battery percentage. The current gauge's scale is not checked against a meter.
- The radio's power saving has had no soak test.
- Over Wi-Fi the name `homemini.local` is not answered at the set-up Mac, and the fault is not in the box (traced 2026-12-09). The Mac's question arrives on the box's `wlan0`, and the box sends its answer there; asked directly at its Wi-Fi address the box's name service answers; plain broadcast and direct packets from the box reach the Mac. What does not reach the Mac over Wi-Fi are packets to the name service's group (`224.0.0.251`): none from the box and none from two other devices the box hears, in 30 seconds of listening at both ends; over the cable the same listener hears them. The Mac was on the 5 GHz band, the box on 2.4 GHz. Whether the router fails to pass such packets between its bands or the Mac's side drops them is not settled; the router's own name service does not know the box either. Until then the number on the box's screen is the way in over Wi-Fi; a fixed address by a reservation on the router would make it lasting.
- The temperature reading is not compared against 3.18.
- The charger and battery drivers follow vendor code; of the chips' datasheets only that of the charger's sister chip (NCP1855) was read.

## 12. Versions used

| Component | Version |
|---|---|
| macOS | Darwin 25.5, Apple Silicon |
| Docker Desktop | 29.9.2 |
| Python | 3.12.3 |
| Android platform tools | 37.0.1 |
| mtkclient | 2.1.4, commit `f591dcf` |
| pmbootstrap | 3.12.1 |
| Package tree | `499ee5fd9c`, 2026-11-26, channel edge |
| 3.18 kernel source | `asus-mt6737-dev/android_kernel_asus_mt6737`, commit `929eaf8a` |
| Compiler for the 3.18 kernel | GCC 6 from the package tree |
| 7.0 kernel source | `gitlab.com/mt6735-mainline/linux`, branch `mt6735-stable-7.0.y`, commit `046883c0c`, 7.0.10 |
| Wi-Fi stack for the 7.0 kernel | `frank-w/BPI-Router-Linux`, branch `6.0-mt6625`, commit `7a062657c7c0` |
| Compiler for the 7.0 kernel | clang 20.1.8 and LLD from Alpine 3.22 (the ready-built Nura kernel: clang 22.1.8) |

## 13. Sources

- [Nura wiki: MediaTek MT6735 family](https://wiki.nura.eco/wiki/MediaTek_MT6735)
- [Nura wiki: Asus Zenfone 3 Max](https://wiki.nura.eco/wiki/Asus_Zenfone_3_(asus-zenfone3max))
- [Nura wiki: Vernee Thor, Wi-Fi on the same chip family](https://wiki.nura.eco/wiki/Vernee_Thor_(vernee-k506))
- [Nura wiki: Nokia 3, a sibling on MT6737](https://wiki.nura.eco/wiki/HMD_Global_Nokia_3_(nokia-NE1))
- [Nura wiki: Galaxy J2 Prime, a sibling on MT6737T](https://wiki.nura.eco/wiki/Samsung_Galaxy_J2_Prime_(samsung-grandpplteub))
- [Nura wiki: WiFi, MediaTek section](https://wiki.nura.eco/wiki/WiFi)
- [3.18 kernel source and device trees: asus-mt6737-dev](https://github.com/orgs/asus-mt6737-dev/repositories)
- [Mainline development for this chip family: mt6735-mainline](https://gitlab.com/mt6735-mainline)
- [openmttools, the open Wi-Fi loader and launcher](https://gitlab.com/Dahrkael/openmttools)
- [The vendor Wi-Fi stack carried to newer kernels: frank-w's BPI-Router-Linux](https://github.com/frank-w/BPI-Router-Linux)
- [mtkclient](https://github.com/bkerler/mtkclient)
