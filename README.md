# HomeMini

Plain Linux on the ASUS ZenFone 3 Max (ZC520TL, `ASUS_X008D`, MediaTek MT6737T): kernel 7.0, Wi-Fi, SSH, a capped charge. No Android, no bootloader unlock, no soldering, no serial cable. Everything needed to do the same to another phone of this model is here, in the order that works.

One phone was harmed repeatedly in the making of this repository, so that the next one need not be.

<img src="docs/pictures/screen-status.png" width="300" alt="the box's own screen on kernel 7.0">

The box's own screen, copied from its framebuffer on 2026-12-09. Two lines are blanked: the network's name and the box's address stand under "wi-fi connected".

## What comes out

- **System:** Nura edge (the former postmarketOS; Alpine Linux underneath), OpenRC, managed over SSH.
- **Kernel:** Linux 7.0.10 from the [mt6735-mainline](https://gitlab.com/mt6735-mainline/linux) tree, plus what that tree lacked for this phone and is written here: a device tree, five drivers, a start method for the processor cores, and MediaTek's Wi-Fi stack dragged forward by the hair from a 6.0 tree of another chip.

| | On kernel 7.0 |
|---|---|
| Processor | all four cores (the firmware starts one and wishes good luck with the rest); they slow down to a quarter of their speed, at a lower voltage, while the box waits |
| Storage | internal flash, 22 GB free |
| Wi-Fi | yes, joins by itself at every start; a new network is typed on the glass, a stored one chosen by a tap |
| USB | a network and a serial port over the cable |
| Charging | capped at 4.10 V, stopped outside 0–45 °C, "Full" told from the battery's own current |
| Battery | voltage, temperature, current; switch-off at 3.40 V, start when the cable returns |
| Screen | text and status lines, dark after a minute, real panel sleep |
| Touch | yes, with a driver the kernel had all along; its chip is powered only while the screen is lit |
| Clock | the clock chip, right from the first second (after a fix for the year 1968, no joke) |
| Watchdog | hardware; a hung system restarts itself |
| Firewall | nftables |
| Draw | about 130 mA idle with the cores slowing down; 14 h 36 min on the battery, measured before that, at 177 mA |

Not built, because a box on a shelf makes no calls: modem, sound, camera, 3D, Bluetooth, GPS, FM radio. The battery percentage is absent on purpose: the vendor's figure stands at 60 % for ever and means nothing, and an honest blank beats a confident lie.

## The fast road

The whole procedure is [docs/GUIDE.md](docs/GUIDE.md), written for an AI agent with a shell on a Mac and a person for the few physical acts. The road has two legs, and the second stands on the first: the same root filesystem serves both kernels.

| # | Step | Guide |
|---|---|---|
| 0 | What is needed: a Mac on Apple Silicon, Docker, Python, about 20 GB, no root. **Everything on the phone is erased.** | 3 |
| 1 | Host tools and mtkclient with its one patch | 6.1, 6.2 |
| 2 | The phone prepared under Android | 6.3 |
| 3 | **The stock firmware read out and checked**, the radio calibration with it | 6.4, 6.5 |
| 4 | Build container, the 3.18 kernel package, the device and Wi-Fi packages, images | 6.6 – 6.9 |
| 5 | Writing to the phone, first start, Wi-Fi | 6.10 – 6.12 |
| 6 | Kernel 7.0: sources, device tree, boot image, the project's own kernel | 7.1 – 7.5 |
| 7 | What 7.0 then does by itself, driver by driver | 7.6 – 7.16 |

Step 3 is the one that must not be skipped, however dull it looks: the backup holds the IMEI and the radio calibration, and without them the Wi-Fi is gone for good.

When something goes wrong — and it bloody well will — the place to look first is **section 8 of the guide, a table of symptoms, causes and cures**, and after it section 9, debugging with no serial cable at all.

## What saves the most time

Each line cost an evening or more. The full list with reasons is section 5 of the guide.

- **No unlock is needed.** The bootloader starts an unsigned kernel without a murmur. Time spent on unlocking is time thrown overboard.
- **The phone is caught at the moment of start, never with the power button.** A session begun with the power button dies seconds later, every time.
- **Boot-ROM mode (both volume keys) is a dead end**, not a rescue.
- **`bootopt=64S3,32N2,64N2` is the first word of the kernel command line**, or the 64-bit kernel is started as 32-bit and the phone hangs at the logo.
- **Only about the first 100 characters of the command line arrive.** The rest is dropped without a word.
- **The 3.18 initramfs is gzip**, the filesystems are made without the newest ext4 options, and nothing uses loop devices. Kernel 3.18 chokes on all three.
- **Kernel 7.0 switches off whatever nothing claims, 30 seconds after start** — on this phone the USB supply among them. The device tree here marks what must live.
- **The watchdog's interrupt stays out of the device tree.** With it the kernel feeds the dog exactly as often as the dog bites.
- **The charger chip forgets its settings the moment the cable goes.** A running phone plugged in again says "Full" at 3.6 V and quietly empties. The driver here writes them again; any other must too.
- **A touch driver that powers its chip "only while somebody listens" powers it for ever**, because on a normal system somebody always listens. The input layer's `inhibited` file is the real switch.
- **The kernel shows the cores' supply at 600 mV, and it lies.** Its table for the power chip reads another supply's register; a voltage set through it would land there too. Corrected here, and nothing about processor speed should be built before it.
- **A slower clock alone saves little; the voltage it permits saves the rest.** Idle at a quarter speed and 0.95 V the box draws a fifth less. The vendor's table of speeds and voltages is in its 3.18 source, free for the reading.
- **The stock device tree's idle states are a trap on 7.0.** Given to the kernel, the firmware's sleep call never comes back and the phone restarts in a loop half a second into its start. The vendor's kernel does not use them either.
- **Two debug files must never be read on 7.0:** the clock summary and the register dumps. Each hangs a processor core.
- **A locked Mac gives a freshly started phone no network over the cable** and says nothing about it.
- **A kernel tree is not unpacked on a Mac's default filesystem.** Kernels are built in the container.

## What is in here

| Path | What |
|---|---|
| [docs/GUIDE.md](docs/GUIDE.md) | the procedure, the ground rules, the table of symptoms, the open items, versions and sources |
| [docs/ACCESS.md](docs/ACCESS.md) | how the finished box is reached |
| [kernel-drivers/](kernel-drivers/) | charger (NCP1854), battery and gauge (MT6328), power-off, screen sleep, processor speed, core start-up, temperature sensors, the clock fix; `apply.py` puts them into a kernel tree |
| [kernel-wifi/](kernel-wifi/) | the Wi-Fi stack's patch for 7.0 |
| [port/](port/) | the device package, the 3.18 kernel package with its patches, the device tree for 7.0 |
| [tools/](tools/) | catching the phone at start, reading and writing it from a Mac, building kernels and boot images, flashing with a way back |

## What is not in here, and will not be

- **The vendor's firmware.** The Wi-Fi firmware and the stock images are proprietary and are read from one's own phone; the guide says how. Firmware-mirror sites are not used: a stranger's binary blob is a pig in a poke with radio access.
- **Any backup of any phone.**
- Passwords, addresses, network names and serial numbers. Looking for them is a waste of a good evening.

## Who wrote this

The owner of the phone gave the orders, pressed the buttons and caught the phone when it fell off the cable. The typing — drivers, tools and the guide — was done by an AI assistant.

## Sea stories

Short ones, for the watch below. Each is a row in the guide's table of symptoms.

- The phone froze dead when its clock was slowed by one per cent. Half a day of blaming the clock later, the culprit was the watchdog: fed every 5.0 seconds, biting after 5.0 seconds. A watchdog with no slack at all is not a guard, it is a bloody landmine.
- The screen's light refused to go out. It was told "off" and the panel was put to sleep a moment later, so the order never arrived: the light only listens while the picture runs. A hundred milliseconds of patience cured 260 mA. Some crew members are like that too.
- A locked Mac gives a freshly started phone no network and keeps quiet about it. The flashing tool took the silence for death and tried, twice, to write the old image back over a perfectly healthy kernel it could not even reach. Never trust a single witness, least of all a sleeping one.
- The charger chip was asked for days whether the battery was full. It never said yes, because the phone drinks through the same straw the chip measures. The battery's own ammeter answered in ten seconds.
- Reading one debug file in a loop hangs a processor core and takes the phone down with it. It is in the guide as a trap, and the trap was found the honest way: by stepping in it.
- The vendor kernel reports a load average of 7 on an idle phone. Seven sleeping threads, each counted as hard at work. Every office has that department.

## Before trying this at home

- The guide is written from one conversion of one phone, in the order that worked, and was not replayed from a clean start. What was never run as written is marked.
- The tools write raw partitions. Pointed at the wrong one they turn a phone into a paperweight with a nice screen. The rules are numbered for a reason.
- A phone battery kept on a charger for months wants a charge cap and a look for swelling now and then. The cap is built; the looking stays a human duty.
- The kernel here is a private build. It gets security fixes only when somebody rebuilds it, so such a box belongs on a home network and nowhere near the open internet.

## Licence

Free to use for anything: the tools, the package files and the documents are under the BSD Zero Clause licence, see [LICENSE](LICENSE) — no conditions, not even a credit. The kernel drivers, kernel patches and the device tree derive from the Linux kernel and keep the licence named in their own headers (GPL-2.0, the device tree BSD-3-Clause). No warranty of any kind: if it breaks, both halves may be kept.
