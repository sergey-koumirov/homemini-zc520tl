# Reaching the box without the Mac it was set up from

The box accepts SSH logins by key and by password. The set-up Mac has its key installed; every other device logs in with the password.

## What is needed

| | |
|---|---|
| A device on the same home network | The firewall admits SSH from private network addresses only; from the internet the box cannot be reached. |
| Login name | `user` |
| Password | A long random passphrase. |
| Address | `homemini.local`, or the number shown on the box's screen under the network name. |

**The password exists in one place only:** the file `tools/pmb/device-password.txt` in this repository's folder on the set-up Mac. It is not in git. A second copy — in a password manager or on paper — has to be made while that Mac is at hand; without the Mac the file cannot be read.

## Logging in

From a computer (macOS, Linux, or Windows PowerShell):

```bash
ssh user@homemini.local
```

At the first connection the SSH program shows the box's key fingerprint and asks whether to go on. The true fingerprint can be read beforehand from the set-up Mac and kept with the password:

```bash
ssh user@homemini.local 'ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub'
```

From a phone or tablet: any SSH app, with host `homemini.local`, user `user` and the password. Where the name is not found (some Android devices do not look up `.local` names), the address from the box's screen is used instead.

Administrative commands are run with `sudo`, which asks for the same password. There is no root login.

## Without Wi-Fi: over the cable

The box, plugged into a computer by USB, appears there as a network adapter, and the computer gets an address from it by itself:

```bash
ssh user@172.16.42.1
```

Tested from macOS. Linux is expected to work the same way; Windows was not tried.

## Sparing a device the password

A device that is to log in often can install its own key once, with the password:

```bash
ssh-copy-id user@homemini.local
```

## Limits to know

- Three password tries per connection; repeated failures from one address are slowed down by the SSH service itself.
- A password login was tested from the set-up Mac only (with its key switched off for the test), by name and over the cable; not from a second device.
- The name `homemini.local` reached the set-up Mac over the cable only. Over Wi-Fi the box answers, but its answer did not arrive at the Mac (2026-12-09; the Mac on the router's 5 GHz band, the box on 2.4 GHz; the same was true of other devices' announcements, so the box is not at fault). Where the name is not found, the number on the box's screen is the sure way.
- **If the password is lost,** a device whose key is installed can still log in, but cannot run `sudo`, so it cannot set a new password. The way back is then the one for a broken system: writing the system again from the set-up Mac (`docs/GUIDE.md`, section 6.10).
