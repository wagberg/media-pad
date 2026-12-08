# Media pad

Open firmware and a browser settings page that turn the cheap 3-key + 1-knob USB
macro pad (CH552G chip, often sold as "Mini 3 keys + knob", factory USB ID
`1189:8890`) into a media remote: separate Play and Pause keys, Next/Previous,
volume on the knob, coloured key lights.

**Settings page and flasher: https://wagberg.github.io/media-pad/**
(Chrome, Edge or another Chromium browser; Android works too.)

## What it does

| Input | Default action |
|---|---|
| Key 1 | Play |
| Key 2 | Pause |
| Key 3 | Next; held = Previous |
| Knob | Volume; push = Mute |

- Every key (short and held), the knob push and both knob directions can be set to any
  media action on the settings page. Settings are kept on the pad.
- Want one key for Play and Pause? See "Which action to use" below.
- There are two profiles, both the same by default; the second is for another use.
  Holding the knob switches between them once that is turned on in the settings
  (off by default).
- Key 1 glows while the pad thinks music is playing, Key 2 while paused. Pressed keys
  flash. Each key has its own colour, set on the settings page.

The pad cannot know whether music is really playing; it remembers what its own keys
last did.

### Separate Play and Pause, and the Logitech USB ID

The point of separate Play and Pause keys is that pressing Play never pauses and the
other way around. Getting a real "pause" through to Android needs a trick: the pad
reports the USB ID of a Logitech receiver (`046D:C532`). **This is not a Logitech
product and is not made or endorsed by Logitech**; the pad names itself "MediaPad".

#### What each action does, per system (tested)

| System | Play | Pause | Play/Pause toggle |
|---|---|---|---|
| Android | plays only | pauses only | does nothing |
| iPadOS | plays only | pauses only | toggles, no delay |
| Windows 11 | toggles | toggles | toggles |
| Linux (CachyOS) | toggles | does nothing | toggles |
| macOS | not tested | not tested | not tested |

So separate Play and Pause keys only behave as such on Android and iPadOS. On
Windows and Linux every key that does anything toggles.

**Which action to use:**

| System | Separate keys | One key for both |
|---|---|---|
| Android | Play + Pause (default) | Key 1: "Play or Pause (remembered)" |
| iPadOS | Play + Pause (default) | Key 1: "Play/Pause toggle" |
| Windows 11 | not possible | Key 1: any of them |
| Linux | not possible | Key 1: Play or "Play/Pause toggle" |

"Play or Pause (remembered)" sends Play or Pause depending on what the pad's own keys
did last, so it can get out of step if you pause from the phone or tablet; one press
on the Pause key puts it right again. On Linux it only half works (its Pause does
nothing). On a Linux desktop you can map the keys to `playerctl play` /
`playerctl pause` yourself to get separate keys.

#### How a key press reaches the system

The pad is a USB HID device that sends "consumer control" usages, the codes media
keys use:

| Action | HID usage | Linux / Android kernel key |
|---|---|---|
| Play | `0xB0` | `KEY_PLAY` |
| Pause | `0xB1` | `KEY_PAUSE` |
| Play/Pause toggle | `0xCD` | `KEY_PLAYPAUSE` |
| Next, Previous | `0xB5`, `0xB6` | `KEY_NEXTSONG`, `KEY_PREVIOUSSONG` |
| Stop | `0xB7` | `KEY_STOPCD` |
| Mute, Volume up/down | `0xE2`, `0xE9`, `0xEA` | `KEY_MUTE`, `KEY_VOLUMEUP`, `KEY_VOLUMEDOWN` |

The catch is `KEY_PAUSE`: Linux uses the same key code for the keyboard's Pause/Break
key. What happens next depends on the system:

- **Android** turns kernel keys into Android key codes with a key layout file, chosen by
  the device's USB vendor and product ID. The default, `Generic.kl`, maps `KEY_PAUSE` to
  `BREAK`, so Pause does nothing. Android also ships `Vendor_046d_Product_c532.kl` for
  a Logitech receiver, which maps `KEY_PAUSE` to `MEDIA_PAUSE`. That is why the pad uses
  that ID. `KEY_PLAY` becomes `MEDIA_PLAY` in both layouts. The Logitech layout has no
  entry for `KEY_PLAYPAUSE`, so the Play/Pause toggle does nothing on Android.
- **Linux desktops** treat `KEY_PLAY` like play/pause and see `KEY_PAUSE` as the
  Pause/Break key, so it does not reach the music player.
- **Windows** treats all three as play/pause.
- **iPadOS** keeps Play, Pause and Play/Pause apart.

#### Why the USB interfaces look odd

On Linux the `hid-logitech-dj` driver claims devices with ID `046D:C532` and rejects a
plain keyboard on interfaces 0 to 2, since a real receiver uses those for its own
purposes. So the pad puts three empty interfaces first and the keyboard on interface 3.
Interface 0 is the one the settings page talks to over WebUSB.

## Flashing

> **The factory firmware cannot be backed up or restored.** The CH552 does not let
> anyone read it out. Flashing this firmware is a one-way step.

The chip has a bootloader in read-only memory, so it can always be flashed again. How
the pad gets into it:

| Pad runs | How to enter the bootloader |
|---|---|
| this firmware | "Update firmware" on the settings page, or hold Key 1 while plugging in, or hold Key 1 + Key 3 for 5 s (all lights go white) |
| the factory firmware, or a broken flash | open the pad and, while plugging it in, either connect pin 12 (P3.6, USB D+) of the CH552G to 5 V (pin 15, VCC) through a 1 kΩ resistor, or connect pin 3 (P1.5) to GND (pin 14). If one does not work, try the other. |

In bootloader mode the pad shows up as USB `4348:55e0`.

### From the browser

Open the settings page and press "Update firmware" (pad on this firmware) or "Flash a
pad in bootloader mode". The page flashes the firmware it ships with.

- **Linux:** install the udev rules (below) first.
- **Windows:** the bootloader needs the WinUSB driver once. Put the pad in bootloader
  mode, start [Zadig](https://zadig.akeo.ie/), Options → List All Devices, pick the
  device with USB ID `4348 55E0`, choose WinUSB and press Install. (The pad itself
  needs no driver for the settings page.)
- **Android and macOS:** nothing to install.

### From the command line

Needs `sdcc` and `pyusb` (Arch: `sudo pacman -S sdcc python-pyusb`).

```bash
cd firmware
make bin                              # builds media_pad.bin
python3 tools/chprog.py media_pad.bin # with the pad in bootloader mode
```

`make publish` builds and copies the firmware to `docs/firmware/`, where the web
flasher picks it up.

## Linux: udev rules

Lets your user account reach the pad and the bootloader without root:

```bash
sudo cp udev/70-media-pad.rules /etc/udev/rules.d/
sudo udevadm control --reload
```

Then replug the pad.

## Repository

| Path | What |
|---|---|
| `firmware/` | Firmware source (`media_pad.c`), CH55x library (`include/`), `Makefile`, `tools/chprog.py` |
| `docs/` | The settings page and web flasher (served by GitHub Pages), plus the built firmware |
| `udev/` | Linux udev rules |

The settings protocol (vendor requests on interface 0) is described at
`VENDOR_request()` in `firmware/media_pad.c`. On Windows the pad reports Microsoft OS
2.0 descriptors, so WinUSB is bound to the settings interface without a driver install.

## Credits and licence

- Firmware built on Stefan Wagner's ([wagiminator](https://github.com/wagiminator))
  CH55x libraries and MacroPad Mini, via [biemster](https://github.com/biemster)'s
  3keys_1knob and [MisterRager](https://github.com/MisterRager/3keys_1knob)'s
  consumer-key branch.
- `firmware/tools/chprog.py` and the web flasher's protocol: chprog by Stefan Wagner,
  based on chflasher (Aaron Christophel) and wchprog.

See [LICENSE](LICENSE): firmware under CC BY-SA 3.0, the page and flasher under MIT.
