#!/usr/bin/env python3
"""Battery voltage and temperature, and the Wi-Fi state, as large text on the phone's screen.

The text console has no font taller than 32 pixels, so the lines are drawn straight into the
framebuffer: the glyphs of a console font, enlarged by whole factors. The console itself is
put into graphics mode meanwhile, so that it does not draw over the picture.

The screen's light goes off a minute after the last press of a button or touch of the glass;
any button lights it, and a volume button puts a lit screen to sleep at once.

Where the glass answers (kernel 7.0), a tap on the lit screen opens two pages for Wi-Fi: the
stored networks, one tap to join one, and a new network typed on the glass. Nothing is searched
for, and a network is stored only when joining it worked.
"""
import fcntl
import glob
import gzip
import os
import select
import signal
import struct
import subprocess
import sys
import time

SUPPLY = "/sys/class/power_supply"
FB = "/sys/class/graphics/fb0"
FONT = "/usr/share/consolefonts/ter-132b.psf.gz"
KDSETMODE, KD_TEXT, KD_GRAPHICS = 0x4B3A, 0, 1
GREEN = bytes((0x55, 0xFF, 0x55, 0x00))     # blue, green, red, unused
# The voltage at which the phone's own software switches it off (SHUTDOWN_SYSTEM_VOLTAGE in the
# vendor's 3.18 kernel). Shown next to the present voltage: the distance to empty.
POWER_OFF_UV = 3400000
BLACK = bytes(4)
LIGHT = "/sys/class/backlight/*/bl_power"
PANEL = "/sys/class/lcd/*/lcd_power"
# the touch screen (kernel 7.0), the only input device on an I2C bus: its chip is powered only while this says 0
TOUCH = "/sys/bus/i2c/devices/*/input/input*/inhibited"
LIT_SECONDS = 60
# one event of an input device on a 64-bit system: the time in two words, type, code, value
EVENT = struct.Struct("qqHHi")
EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
VOLUME_KEYS = (114, 115)
ABS_MT_SLOT, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID = 0x2F, 0x35, 0x36, 0x39
# the keyboard's three layers, ten keys a row; a space is no key
KEYS = (("1234567890", "qwertyuiop", "asdfghjkl ", "zxcvbnm   "),
        ("1234567890", "QWERTYUIOP", "ASDFGHJKL ", "ZXCVBNM   "),
        ("!\"#$%&'()*", "+,-./:;<=>", "?@[\\]^_`{|", "}~        "))
# the name a new network is stored under until joining it has worked
TRIAL = "homemini-new"
JOIN_SECONDS = 30


class Font:
    """A PSF2 console font: one bitmap per glyph and a table from characters to glyphs."""

    def __init__(self, path):
        data = gzip.open(path).read()
        magic, _, hdr, flags, count, size, self.height, self.width = struct.unpack_from("<8I", data)
        if magic != 0x864AB572:
            raise ValueError("not a PSF2 font: " + path)
        self.rowbytes = (self.width + 7) // 8
        self.glyphs = [data[hdr + i * size:hdr + (i + 1) * size] for i in range(count)]
        self.index = {chr(i): i for i in range(min(count, 128))}
        if flags & 1:
            # per glyph: the characters it stands for, then 0xFF; 0xFE starts combined forms
            for i, entry in enumerate(data[hdr + count * size:].split(b"\xff")[:count]):
                for ch in entry.split(b"\xfe")[0].decode("utf-8", "ignore"):
                    self.index[ch] = i

    def rows(self, text):
        """The text as rows of 0 and 1, one list per pixel row."""
        glyphs = [self.glyphs[self.index.get(ch, self.index.get("?", 0))] for ch in text]
        out = []
        for r in range(self.height):
            row = []
            for g in glyphs:
                bits = int.from_bytes(g[r * self.rowbytes:(r + 1) * self.rowbytes], "big")
                row += [(bits >> (self.rowbytes * 8 - 1 - x)) & 1 for x in range(self.width)]
            out.append(row)
        return out


class Screen:
    def __init__(self):
        self.width, self.height = (int(v) for v in open(FB + "/virtual_size").read().split(","))
        self.stride = int(open(FB + "/stride").read())
        if int(open(FB + "/bits_per_pixel").read()) != 32:
            raise ValueError("only 32 bits per pixel are handled")
        self.fd = os.open("/dev/fb0", os.O_RDWR)
        self.blank = bytes(self.stride)
        self.lines = []
        self.drawn = {}

    def gap(self, pixels):
        self.lines += [self.blank] * pixels

    def text(self, font, text, scale):
        """One centred line of text; the scale is reduced until the line fits."""
        while scale > 1 and len(text) * font.width * scale > self.width:
            scale -= 1
        if (text, scale) not in self.drawn:
            # kept: a page of keys is drawn again at every tap
            if len(self.drawn) > 60:
                self.drawn.clear()
            left = max(0, (self.width - len(text) * font.width * scale) // 2)
            lines = []
            for row in font.rows(text):
                line = BLACK * left + b"".join((GREEN if bit else BLACK) * scale for bit in row)
                lines += [line[:self.width * 4].ljust(self.stride, b"\0")] * scale
            self.drawn[text, scale] = lines
        self.lines += self.drawn[text, scale]

    def show(self):
        frame = b"".join(self.lines[:self.height])
        os.pwrite(self.fd, frame.ljust(self.stride * self.height, b"\0"), 0)
        self.lines = []


def read(name, prop):
    try:
        with open(os.path.join(SUPPLY, name, prop)) as f:
            return f.read().strip()
    except OSError:
        return None


def chip_temp(zone_type):
    """One of the chip's own temperatures in degrees, where the kernel has its sensors."""
    for zone in glob.glob("/sys/class/thermal/thermal_zone*"):
        try:
            if open(zone + "/type").read().strip() == zone_type:
                return "%.1f °C" % (int(open(zone + "/temp").read()) / 1000)
        except (OSError, ValueError):
            pass
    return "no reading"


def wifi():
    """State of wlan0, the name of its network and the box's address there, from NetworkManager."""
    try:
        out = subprocess.run(["nmcli", "-g", "GENERAL.STATE,GENERAL.CONNECTION,IP4.ADDRESS",
                              "dev", "show", "wlan0"],
                             capture_output=True, text=True, timeout=4).stdout.split("\n")
    except (OSError, subprocess.SubprocessError):
        return "no reading", "", ""
    if not out[0]:
        return "off", "", ""
    # "100 (connected)"; then the stored network, named after the network itself; then
    # "address/prefix", several divided by " | "
    state = out[0].partition("(")[2].rstrip(")") or out[0]
    if state != "connected" or len(out) < 3:
        return state, "", ""
    return state, out[1], out[2].split("|")[0].strip().partition("/")[0]


def light(on):
    """Switches the screen's light, the panel itself and the touch screen, where the kernel has devices for them."""
    # the panel wakes before the light comes on, and sleeps after it has gone off
    steps = ((PANEL, "0"), (LIGHT, "0"), (TOUCH, "0")) if on else ((TOUCH, "1"), (LIGHT, "4"), (PANEL, "4"))
    for pattern, value in steps:
        for path in glob.glob(pattern):
            try:
                with open(path, "w") as f:
                    f.write(value)
            except OSError:
                pass


def draw(screen, font):
    uv = read("mt6328-battery", "voltage_now")
    # into the battery; negative while it feeds the phone (kernel 7.0 only)
    ua = read("mt6328-battery", "current_now")
    temp = read("mt6328-battery", "temp")
    status = read("ncp1854-charger", "status") or "no charger driver"
    health = read("ncp1854-charger", "health")
    if health in ("Overheat", "Cold"):
        status += ": too " + ("hot" if health == "Overheat" else "cold")
    # the charger chip's own phase (kernel 7.0 only); the status has one word for all of them
    phase = read("ncp1854-charger", "charge_state")
    target = read("ncp1854-charger", "constant_charge_voltage")
    wifi_state, network, address = wifi()

    screen.gap(60)
    screen.text(font, status.lower(), 2)
    screen.gap(10)
    screen.text(font, phase or "", 2)
    screen.gap(40)
    if uv and ua:
        screen.text(font, "%.2fv / %+dma" % (int(uv) / 1e6, round(int(ua) / 1000)), 3)
    else:
        screen.text(font, "%.2f v" % (int(uv) / 1e6) if uv else "no reading", 3)
    screen.gap(30)
    screen.text(font, "target %.2f v" % (int(target) / 1e6) if target else "", 2)
    screen.gap(10)
    screen.text(font, "power off %.2f v" % (POWER_OFF_UV / 1e6), 2)
    screen.gap(60)
    # the chip has three sensors, none of them per core
    for label, zone_type in (("cpu", "cpu-thermal"), ("gpu", "gpu-thermal"), ("modem", "modem-thermal")):
        screen.text(font, "%-8s%s" % (label, chip_temp(zone_type)), 2)
        screen.gap(10)
    screen.text(font, "%-8s%s" % ("battery", "%.1f °C" % (int(temp) / 10) if temp else "no reading"), 2)
    screen.gap(60)
    # in brackets where the glass answers: a tap opens the Wi-Fi pages
    screen.text(font, "[ wi-fi %s ]" % wifi_state if glob.glob(TOUCH) else "wi-fi " + wifi_state, 2)
    screen.gap(10)
    screen.text(font, network, 2)
    screen.gap(10)
    screen.text(font, address, 2)
    screen.gap(60)
    screen.text(font, os.uname().release + "   " + time.strftime("%H:%M %Z"), 2)
    screen.show()


class Touch:
    """Turns the touch screen's events into taps: the places where a finger came down."""

    def __init__(self):
        self.slot, self.at, self.down = 0, {}, set()

    def taps(self, data):
        out = []
        for i in range(0, len(data) - EVENT.size + 1, EVENT.size):
            _, _, kind, code, value = EVENT.unpack_from(data, i)
            if kind == EV_ABS and code == ABS_MT_SLOT:
                self.slot = value
            elif kind == EV_ABS and code == ABS_MT_TRACKING_ID and value >= 0:
                self.down.add(self.slot)
            elif kind == EV_ABS and code in (ABS_MT_POSITION_X, ABS_MT_POSITION_Y):
                # the kernel sends a position only when it changed, so the last one is kept
                self.at.setdefault(self.slot, [0, 0])[code - ABS_MT_POSITION_X] = value
            elif kind == EV_SYN:
                out += [tuple(self.at[slot]) for slot in self.down if slot in self.at]
                self.down.clear()
        return out


class Pages:
    """What the Wi-Fi pages hold between taps."""

    def __init__(self):
        self.spots, self.todo = [], None
        self.go("status")

    def go(self, page):
        """Another page; what was typed is dropped."""
        self.page, self.note, self.forget = page, "", False
        self.name, self.secret, self.field, self.layer = "", "", "name", 0


def presses(data):
    """The codes of the keys that went down in a block of input events."""
    return [code for _, _, kind, code, value in EVENT.iter_unpack(data) if kind == EV_KEY and value == 1]


def nmcli(*args, wait=4):
    """Runs nmcli with a limit on its time; its output, or None when it failed."""
    try:
        done = subprocess.run(["nmcli", "--wait", str(wait)] + list(args),
                              capture_output=True, text=True, timeout=wait + 15)
    except (OSError, subprocess.SubprocessError):
        return None
    return done.stdout if done.returncode == 0 else None


def plain(name):
    """A name as nmcli's short form of output gives it: a colon or a backslash has a backslash before it."""
    return name.replace("\\:", ":").replace("\\\\", "\\")


def saved():
    """The stored Wi-Fi networks as (name, active) pairs."""
    out = nmcli("-t", "-f", "TYPE,ACTIVE,NAME", "connection", "show") or ""
    found = [line.split(":", 2) for line in out.splitlines()]
    return [(plain(name), active == "yes") for kind, active, name in found if kind == "802-11-wireless"]


def join(ui):
    """Joins the stored network a tap asked for, or tries the typed one and stores it only if that worked."""
    kind, name = ui.todo
    ui.todo = None
    before = next((n for n, active in saved() if active), None)
    if kind == "saved":
        ok = nmcli("connection", "up", "id", name, wait=JOIN_SECONDS) is not None
    else:
        # a fresh look around: a network switched on a moment ago is not in the old list
        seen = nmcli("-t", "-f", "SSID", "dev", "wifi", "list", "--rescan", "yes", wait=15) or ""
        if name not in [plain(line) for line in seen.splitlines()]:
            ui.note = "not found"
            return
        nmcli("connection", "delete", "id", TRIAL)
        password = ("password", ui.secret) if ui.secret else ()
        ok = nmcli("dev", "wifi", "connect", name, *password, "name", TRIAL, wait=JOIN_SECONDS) is not None
        if ok:
            # an older entry of this name is replaced
            nmcli("connection", "delete", "id", name)
            nmcli("connection", "modify", "id", TRIAL, "connection.id", name)
        else:
            nmcli("connection", "delete", "id", TRIAL)
    if ok:
        # the one joined by hand is preferred from now on, where several are in reach
        for other, _ in saved():
            nmcli("connection", "modify", "id", other,
                  "connection.autoconnect-priority", "10" if other == name else "0")
        ui.go("saved")
        ui.note = "joined"
    else:
        ui.note = "not joined"
        if before:
            nmcli("connection", "up", "id", before, wait=JOIN_SECONDS)


def spot(screen, font, ui, text, pad, tapped):
    """One centred line that answers a tap, `pad` pixels above and below it included."""
    top = len(screen.lines)
    screen.gap(pad)
    screen.text(font, text, 2)
    screen.gap(pad)
    ui.spots.append((top, len(screen.lines), tapped))


def draw_saved(screen, font, ui):
    def chosen(name, active):
        if not ui.forget:
            if not active:
                ui.todo = ("saved", name)
        elif active:
            # without the network it stands on, the box is reached by the cable only
            ui.forget, ui.note = False, "in use"
        else:
            gone = nmcli("connection", "delete", "id", name) is not None
            ui.forget, ui.note = False, "forgot" if gone else "not forgotten"

    def bottom(x):
        if x < 240:
            ui.go("new")
        elif x < 480:
            ui.forget = not ui.forget
            ui.note = "tap a name to forget it" if ui.forget else ""
        else:
            ui.go("status")

    screen.gap(40)
    screen.text(font, "saved networks", 2)
    screen.gap(30)
    for name, active in saved()[:7]:
        spot(screen, font, ui, ("> " if active else "  ") + name, 22,
             lambda x, name=name, active=active: chosen(name, active))
    screen.gap(1000 - len(screen.lines))
    screen.text(font, ui.note, 2)
    screen.gap(1120 - len(screen.lines))
    spot(screen, font, ui, "[ new ]    [ forget ]    [ back ]", 30, bottom)
    screen.show()


def draw_new(screen, font, ui):
    def key(row, x):
        # ten keys, 64 pixels apart, the first one centred at 72
        ch = row[min(9, max(0, (x - 40) // 64))]
        if ch != " ":
            typed(ch)

    def typed(ch):
        if len(getattr(ui, ui.field)) < (32 if ui.field == "name" else 63):
            setattr(ui, ui.field, getattr(ui, ui.field) + ch)

    def control(x):
        if x < 240:
            ui.layer = (ui.layer + 1) % len(KEYS)
        elif x < 480:
            typed(" ")
        else:
            setattr(ui, ui.field, getattr(ui, ui.field)[:-1])

    def done(x):
        if x >= 360:
            ui.go("saved")
        elif ui.name:
            ui.todo = ("new", ui.name)

    screen.gap(30)
    for field, label in (("name", "name: "), ("secret", "pass: ")):
        # the end of a long entry is what shows
        text = ("> " if ui.field == field else "  ") + label + getattr(ui, field)[-37:]
        spot(screen, font, ui, text, 15, lambda x, field=field: setattr(ui, "field", field))
    screen.gap(10)
    screen.text(font, ui.note, 2)
    screen.gap(340 - len(screen.lines))
    for row in KEYS[ui.layer]:
        spot(screen, font, ui, " ".join(row), 28, lambda x, row=row: key(row, x))
    spot(screen, font, ui, "aA#    space    del", 28, control)
    screen.gap(1120 - len(screen.lines))
    spot(screen, font, ui, "[ join ]      [ back ]", 30, done)
    screen.show()


def paint(screen, font, ui):
    ui.spots = []
    if ui.page == "saved":
        draw_saved(screen, font, ui)
    elif ui.page == "new":
        draw_new(screen, font, ui)
    else:
        draw(screen, font)
        if glob.glob(TOUCH):
            ui.spots.append((0, screen.height, lambda x: ui.go("saved")))


def main():
    font = Font(FONT)
    screen = Screen()
    tty = sys.stdin.fileno()

    def leave(*_):
        # hand the screen back to the text console, lit
        light(True)
        try:
            fcntl.ioctl(tty, KDSETMODE, KD_TEXT)
        except OSError:
            pass
        sys.exit(0)

    signal.signal(signal.SIGTERM, leave)
    signal.signal(signal.SIGINT, leave)
    try:
        fcntl.ioctl(tty, KDSETMODE, KD_GRAPHICS)
    except OSError:
        pass    # not started on a console: draw anyway
    buttons = {os.open(path, os.O_RDONLY | os.O_NONBLOCK): path for path in glob.glob("/dev/input/event*")}
    glass = ["/dev/input/" + os.path.basename(path) for path in glob.glob(os.path.dirname(TOUCH) + "/event*")]
    touch, ui = Touch(), Pages()
    lit = None
    dark_at = time.monotonic() + LIT_SECONDS
    while True:
        want = time.monotonic() < dark_at
        if want:
            paint(screen, font, ui)
        elif lit:
            # what was typed is not kept in the dark
            ui.go("status")
        if want != lit:
            lit = want
            light(lit)
        # five seconds, or until a button is pressed or the glass touched
        awake = sleep = False
        for fd in select.select(list(buttons), [], [], 5)[0]:
            data = os.read(fd, EVENT.size * 64)
            if buttons[fd] not in glass:
                # a release is no press: it would light the screen a volume button has just put to sleep
                keys = presses(data)
                sleep = sleep or (lit and any(key in VOLUME_KEYS for key in keys))
                awake = awake or bool(keys)
            else:
                awake = True
                for x, y in touch.taps(data):
                    for top, bottom, tapped in ui.spots:
                        if top <= y < bottom:
                            tapped(x)
                            break
        if ui.todo:
            ui.note = "joining ..."
            paint(screen, font, ui)
            join(ui)
            # taps made while it took its time are dropped
            for fd in buttons:
                try:
                    while True:
                        touch.taps(os.read(fd, EVENT.size * 64))
                except BlockingIOError:
                    pass
            awake = True
        if sleep:
            dark_at = 0
        elif awake:
            dark_at = time.monotonic() + LIT_SECONDS


if __name__ == "__main__":
    main()
