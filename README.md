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
- The pad recognises the system it is plugged into and adapts the play/pause codes to
  it (see "System detection"). All keys blink twice in the system's colour: Android
  green, Apple white, Windows blue, Linux yellow.

The pad cannot know whether music is really playing; it remembers what its own keys
last did.

### Separate Play and Pause, and the Logitech USB ID

The point of separate Play and Pause keys is that pressing Play never pauses and the
other way around. Getting a real "pause" through to Android needs a trick: the pad
reports the USB ID `046D:C532`, which Android knows as the Logitech Revue keyboard
(Google TV, connected through a Logitech receiver). **This is not a Logitech product
and is not made or endorsed by Logitech**; the pad names itself "MediaPad".

Only Android treats the keys differently because of this ID. On Linux the ID only
decides which driver picks up the pad (see "Why the USB interfaces look odd"); Windows
and iPadOS are not known to handle media keys differently per ID.

#### What each code does, per system (tested)

This is what the systems do with the raw codes, i.e. with "System" set to "Nothing"
on the settings page. With detection on, the pad works around the gaps (below).

| System | Play | Pause | Play/Pause toggle |
|---|---|---|---|
| Android | plays only | pauses only | does nothing |
| iPadOS | plays only | pauses only | toggles, no delay |
| Windows 11 | toggles | toggles | toggles |
| Linux (CachyOS) | toggles | does nothing | toggles |
| macOS | not tested | not tested | not tested |

iOS (iPhone) was not tested code by code, but sets the pad up exactly like iPadOS and
the keys worked the same with detection on.

So separate Play and Pause keys only behave as such on Android and iPadOS. On
Windows and Linux every key that does anything toggles.

#### System detection

Each system sets up a USB device in its own way, so the pad can tell from the first
requests which one it is plugged into (found with the debug firmware, see "USB request
log"):

| System | Sign | LED colour |
|---|---|---|
| Windows | asks for Microsoft's OS 2.0 descriptors, or the configuration with 255 bytes | blue |
| Apple | asks for only 8 bytes of the device descriptor, or sends HID SET_PROTOCOL (seen on iPadOS and iOS, which set the pad up identically; macOS not logged yet) | white |
| Android | reads the name strings a second time, asking for 254 bytes | green |
| Linux | resets the bus after the first device descriptor read, and no Android sign within 3 s | yellow |

It then sends the play/pause actions so that they work on that system:

| Action | Android | Apple | Windows | Linux |
|---|---|---|---|---|
| Play | Play | Play | Play (toggles) | Play (toggles) |
| Pause | Pause | Pause | Pause (toggles) | **toggle**, since Pause does nothing |
| Play/Pause toggle | **Play or Pause, remembered**, since the toggle does nothing | toggle | toggle | toggle |
| Stop | Stop | **Pause**, since iPadOS ignores Stop (not tested on iOS) | Stop | Stop |

So "Play/Pause toggle" is the action for one key on every system, and the Pause key
does something on Linux. Separate Play and Pause still only work on Android and
Apple: Windows and Linux make every play code a toggle, and the pad cannot see
whether music is playing.

If no sign is found (another kind of device), the actions are sent as chosen. The
"System" setting on the settings page can fix the system by hand or turn the
adapting off.

"Play or Pause (remembered)" sends Play or Pause depending on what the pad's own keys
did last, so it can get out of step if you pause from the phone or tablet; one press
on the Pause key puts it right again. On a Linux desktop you can map the keys to
`playerctl play` / `playerctl pause` yourself to get separate keys.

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
  the device's USB vendor and product ID. It uses exactly one file per device: a file
  for the device's ID if there is one, otherwise `Generic.kl`. The files are not
  combined (Android's docs do not say so, but the missing Play/Pause below shows it).

  | Kernel key | `Generic.kl` (any other ID) | `Vendor_046d_Product_c532.kl` (this pad) |
  |---|---|---|
  | `KEY_PLAY` (207) | `MEDIA_PLAY` | `MEDIA_PLAY` |
  | `KEY_PAUSE` (119) | `BREAK` | `MEDIA_PAUSE` |
  | `KEY_PLAYPAUSE` (164) | `MEDIA_PLAY_PAUSE` | missing, so the key is dropped |

  So with this ID Pause works and the Play/Pause toggle does not; with an ID that has
  no layout file of its own it is the other way around.

  `Generic.kl` does have a `MEDIA_PAUSE`, on key 201 (`KEY_PAUSECD`), but a USB or
  Bluetooth keyboard cannot send it: Linux's HID driver never produces key 201. It is
  used for Bluetooth headphone buttons (Android's `AVRCP.kl`), HDMI-CEC remotes and an
  infrared remote.

  No layout file allows all three. All 177 files in Android
  ([`frameworks/base/data/keyboards`](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/main/data/keyboards/))
  were checked, and the 191 on a Samsung Galaxy Tab (Android 16; Samsung adds 14,
  mostly game controllers and Samsung and Logitech devices). `c532` is the only one
  that turns a keyboard's Pause into `MEDIA_PAUSE`, and it lacks Play/Pause. Phone
  makers can add their own files, so other devices could differ.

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

## USB request log (debug firmware)

A debug build records how the device the pad is plugged into sets it up: the first 64
USB control requests and bus events after power-up. Systems differ here (for example,
only Windows asks for Microsoft's descriptors), so the log shows what each one does.

```bash
cd firmware
make debug                                   # builds media_pad_debug.bin
python3 tools/chprog.py media_pad_debug.bin  # with the pad in bootloader mode
```

The log lives in the pad's RAM, so it is lost when the pad is unplugged; read it on the
same device it was recorded on:

- **Settings page** (Chrome or Edge on Android, Windows, Linux, macOS): connect the pad,
  open "USB request log" and press "Read the log from the pad". The page's own requests
  are not logged.
- **Typed out** (anywhere, including iPadOS): focus a text field (Notes, an editor),
  hold Key 2 + Key 3 for 3 s. The pad types the log, then paste the text into the box
  on the settings page (on any device) to decode it. Only digits, a–f, space and Enter
  are typed, so the keyboard layout does not matter.

Typed format: the first line is the firmware version and the number of entries
recorded (hex). Then one line per entry, `rt rq vvvv iiii llll`: the request type,
request, value, index and length of the USB SETUP packet, in hex. `ff 00` is a bus
reset, `ff 01` suspend, `ff 02` resume.

Flash the normal firmware again afterwards (from the settings page or `make bin`).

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
