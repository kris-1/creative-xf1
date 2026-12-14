# Creative XF1 for Linux

Controls the DSP of a Creative XF1 speaker from the Omarchy desktop: the 10-band
parametric equalizer with a live frequency-response graph, presets, volume and
mute, and the speaker's desktop mode. It follows the Omarchy theme (light or
dark), its rounding and its language, and works over USB or Bluetooth. On other
desktops it runs too, with a dark palette of its own and the system language
(English, Polish or Danish; anything else falls back to English).

![The equalizer with the "Warm" preset, band 6 selected](docs/img/screenshot.png)

## Install

- Arch Linux: build the package from the recipe in this repository; it installs
  the udev rule for USB access.

  ```sh
  git clone https://github.com/kris-1/creative-xf1
  cd creative-xf1/packaging/aur/creative-xf1 && makepkg -si
  ```

  (`packaging/aur/creative-xf1-git` builds the latest commit instead.) The AUR
  packages `creative-xf1` and `creative-xf1-git` will follow once AUR account
  registration reopens.
- From source: see *Building* below.

## Using it

- Drag a node on the graph to move a band (frequency across, gain up and down).
  The mouse wheel over a node changes its Q; a double click resets its gain.
- The band cards under the graph select a band; the inspector below them has
  exact fields for frequency, gain and Q, the filter type, and the preamp.
- Presets are JSON files in `~/.local/share/creative-xf1/presets/` (the panel
  shows the folder when it is empty); drop files there and press "Reload
  presets". See *Presets* below.
- If the speaker can't be opened over USB, the window says so; see below.

## Shortcuts

| Key | Action |
| --- | --- |
| `1`-`9`, `0` | Select band 1-10 |
| Left / Right | Band frequency (Shift: fine) |
| Up / Down | Band gain, 0.5 dB (Shift: 0.1 dB) |
| `[` / `]` | Band Q down / up |
| Space | Equalizer on / off (to compare) |
| `M` | Mute |
| `+` / `-` | Volume up / down |
| `D` | Cycle desktop mode (Off, Mode 1, Mode 2) |
| `P` | Show or hide the presets |
| `/` or Ctrl+F | Search presets (Esc leaves the field) |
| `R` | Reconnect (when not connected) |
| `?` | Show or hide the shortcuts |
| `Q` | Quit |

## Presets

The app ships no presets of its own. It reads PEQ presets in the format of
Creative's official app (one JSON file per preset, with `Id`, `DisplayName`,
`Category`, `Order` and `Settings[0].PreAmp`/`Bands`). If you have the Android
app's APK, its presets are under
`assets/flutter_assets/assets/eqpreset/generalPEQ/` inside it:

```sh
mkdir -p ~/.local/share/creative-xf1/presets
unzip -j -o your.apk 'assets/flutter_assets/assets/eqpreset/generalPEQ/*.json' \
  -d ~/.local/share/creative-xf1/presets
```

You can also write your own files in the same format: `presets/` in this
repository has a few made-up ones to start from (copy them into the folder).

## USB permission

Over USB the speaker appears as a `hidraw` device that a normal user may not
open. A package installs `share/70-creative-xf1.rules` for you; from a source
build, install it once and replug the cable:

```sh
sudo install -m 644 share/70-creative-xf1.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

Over Bluetooth no setup is needed: the app finds the speaker's BLE endpoint
through BlueZ. The speaker accepts one BLE client at a time, so close the phone
app first.

## Building

```sh
bin/build     # cmake into build/
bin/test      # builds, then runs the tests offscreen
cmake --install build --prefix ~/.local   # adds it to the app launcher
```

Needs Qt 6 (base, declarative with Quick Controls and Shapes, svg), CMake, and a
C++17 compiler.

## Protocol

How the speaker is controlled (framing, commands, events) is written up in
[docs/protocol.md](docs/protocol.md), for anyone building another tool for it.

## What it sends to the speaker

Only reads, and these writes: the equalizer bands and on/off, volume, mute, and
the desktop mode. Everything else is refused in code before it reaches the
speaker: there is no firmware update, factory reset, power or OTA command, and
the Bluetooth firmware-update service is never touched.

## Disclaimer

An independent community project, not affiliated with, authorized or endorsed
by Creative Technology Ltd. Creative and XF1 are trademarks of their owners.
The control protocol was worked out by observing the author's own speaker, for
interoperability. Use at your own risk.
