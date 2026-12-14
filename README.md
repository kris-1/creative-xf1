# Creative XF1 for Linux

**Tune your Creative XF1 speaker from the Linux desktop — no phone needed.**

The XF1 hides a capable 10-band parametric equalizer behind a mobile app. This
desktop app gives you the same control from your Linux desktop, over the USB
cable or Bluetooth LE: shape the sound on a live frequency-response graph, keep
your own presets, and switch the speaker's desktop mode, volume and mute. The
equalizer is saved in the speaker itself, so it survives a power cycle and
needs no app running in the background.

![The equalizer with the "Warm" preset and the presets panel](docs/img/screenshot.png)

## Features

- **10-band parametric EQ** you shape by hand: drag the nodes on the graph,
  scroll for Q, or type exact frequency, gain and Q per band. Peaking, low and
  high shelf, low/band/all pass.
- **Live response graph** that draws the sum of all bands and the selected
  band's own contribution, so you see what every change does.
- **Presets** as plain JSON files: your own, nine made-up starting points in
  this repository, and the official factory ones if you extract them from
  Creative's app yourself.
- **Desktop mode, volume and mute**, with the volume of whichever input is
  active (USB, Bluetooth, …); the app follows the changes the speaker
  reports, such as a switched input, live.
- **USB or Bluetooth LE**, picked automatically; no drivers, just a udev rule
  for USB.
- **Keyboard-friendly**: bands, gain, Q, volume, mute, desktop mode and preset
  search all have shortcuts (press `?`).
- **At home on Omarchy**: follows its theme (light or dark), rounding and
  language live. Elsewhere it uses a dark palette of its own and the system
  language (English, Polish or Danish; anything else falls back to English).
- **Safe by design**: a fixed allowlist of confirmed commands; firmware, reset
  and power commands are refused in code (see
  [What it sends to the speaker](#what-it-sends-to-the-speaker)).

## Screenshots

| | |
| --- | --- |
| ![A custom curve drawn by hand, with band 9 selected](docs/img/custom-curve.png) | ![The light Catppuccin Latte theme](docs/img/light-theme.png) |
| Your own curve: boosted lows, a dip at 1 kHz | Follows the Omarchy theme, light ones too |
| ![The interface in Polish, Rosé Pine theme](docs/img/polish.png) | ![A narrow window with the presets panel hidden, Gruvbox theme](docs/img/compact.png) |
| Translated (here Polish) | Fits a narrow window with the presets hidden |

![The keyboard shortcuts overlay](docs/img/shortcuts.png)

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
- Editing never overwrites a preset. The first change to a preset makes a copy
  ("Warm copy") under *My presets*, which becomes the active one and is saved
  automatically as you keep editing; a change with no preset active makes "My
  preset". On your own presets, the pencil (or a double click on the name)
  renames and the bin deletes, after a confirmation in the row.
- Presets are JSON files in `~/.local/share/creative-xf1/presets/` (the panel
  shows the folder when it is empty); drop files there and press "Reload
  presets". See *Presets* below.
- With the equalizer switched off (Bypassed) the graph shows the curve it
  would give, dashed; picking a preset or editing a band switches it on.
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

Your own presets (category `Mine`, shown first as *My presets*) are written by
the app as `<uuid>.json` in the same folder; a band switched off is saved with
`"Enabled": false`. The speaker remembers the name (the first 32 bytes of it) and
the app recognizes the preset again by its id on the next connection.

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
