#!/usr/bin/env python3
"""Battery voltage and temperature, and the Wi-Fi state, as large text on the phone's screen.

The text console has no font taller than 32 pixels, so the lines are drawn straight into the
framebuffer: the glyphs of a console font, enlarged by whole factors. The console itself is
put into graphics mode meanwhile, so that it does not draw over the picture.

The screen's light goes off a minute after the last press of a button; any button lights it.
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
LIT_SECONDS = 60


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

    def gap(self, pixels):
        self.lines += [self.blank] * pixels

    def text(self, font, text, scale):
        """One centred line of text; the scale is reduced until the line fits."""
        while scale > 1 and len(text) * font.width * scale > self.width:
            scale -= 1
        left = max(0, (self.width - len(text) * font.width * scale) // 2)
        for row in font.rows(text):
            line = BLACK * left + b"".join((GREEN if bit else BLACK) * scale for bit in row)
            line = line[:self.width * 4].ljust(self.stride, b"\0")
            self.lines += [line] * scale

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
    """Switches the screen's light and the panel itself, where the kernel has devices for them."""
    # the panel wakes before the light comes on, and sleeps after it has gone off
    for pattern in (PANEL, LIGHT) if on else (LIGHT, PANEL):
        for path in glob.glob(pattern):
            try:
                with open(path, "w") as f:
                    f.write("0" if on else "4")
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
    screen.text(font, "wi-fi " + wifi_state, 2)
    screen.gap(10)
    screen.text(font, network, 2)
    screen.gap(10)
    screen.text(font, address, 2)
    screen.gap(60)
    screen.text(font, os.uname().release + "   " + time.strftime("%H:%M %Z"), 2)
    screen.show()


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
    buttons = [os.open(path, os.O_RDONLY | os.O_NONBLOCK) for path in glob.glob("/dev/input/event*")]
    lit = None
    dark_at = time.monotonic() + LIT_SECONDS
    while True:
        want = time.monotonic() < dark_at
        if want:
            draw(screen, font)
        if want != lit:
            lit = want
            light(lit)
        # five seconds, or until a button is pressed
        pressed = select.select(buttons, [], [], 5)[0]
        for fd in pressed:
            os.read(fd, 4096)
        if pressed:
            dark_at = time.monotonic() + LIT_SECONDS


if __name__ == "__main__":
    main()
