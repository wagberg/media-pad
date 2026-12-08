# Media pad

Open firmware and a browser settings page that turn the cheap 3-key + 1-knob USB
macro pad (CH552G chip, often sold as "Mini 3 keys + knob", factory USB ID
`1189:8890`) into a media remote: separate Play and Pause keys, Next/Previous,
volume on the knob, coloured key lights.

**Settings page and flasher: https://wagberg.github.io/media-pad/**
(Chrome, Edge or another Chromium browser; Android works too.)

## What it does

| Input | Profile 1 (default) | Profile 2 |
|---|---|---|
| Key 1 | Play | Play or Pause, by the remembered state |
| Key 2 | Pause | Pause |
| Key 3 | Next; held = Previous | same |
| Knob | Volume; push = Mute | same |

- Every key (short and held), the knob push and both knob directions can be set to any
  action on the settings page, per profile. Settings are kept on the pad.
- Hold the knob 3 s to switch profile (the lights blink once or twice).
- Key 1 glows while the pad thinks music is playing, Key 2 while paused. Pressed keys
  flash. Each key has its own colour, set on the settings page.

The pad cannot know whether music is really playing; it remembers what its own keys
last did.

### Separate Play and Pause, and the Logitech USB ID

The point of separate Play and Pause keys is that pressing Play never pauses and the
other way around. Android only treats the Pause key as "media pause" for some keyboards:
it picks key layouts by USB ID. So this firmware reports the USB ID of a Logitech
receiver (`046D:C532`), whose layout maps it correctly. **This is not a Logitech product
and is not made or endorsed by Logitech**; the pad names itself "MediaPad".

| System | Play | Pause |
|---|---|---|
| Android | Play | Pause |
| Linux desktop | toggles play/pause | ignored (seen as the keyboard's Pause/Break key) |
| Windows, macOS | not tested | not tested |

On a Linux desktop you can map the keys to `playerctl play` / `playerctl pause`
yourself. If Play/Pause as one key suits you better, set Key 1 to "Play/Pause toggle".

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
