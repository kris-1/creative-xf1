# Creative XF1 for Linux

Controls the DSP of a Creative XF1 speaker from the Omarchy desktop: the 10-band
parametric equalizer with a live frequency-response graph, presets, volume and
mute, and the speaker's desktop mode. It follows the Omarchy theme (light or
dark), its rounding and its language, and works over USB or Bluetooth.

## Using it

- Drag a node on the graph to move a band (frequency across, gain up and down).
  The mouse wheel over a node changes its Q; a double click resets its gain.
- The band cards under the graph select a band; the inspector below them has
  exact fields for frequency, gain and Q, the filter type, and the preamp.
- Presets are JSON files. The folder is shown in the presets panel when it is
  empty; drop files there and press "Reload presets".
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

## USB permission

Over USB the speaker appears as a `hidraw` device that a normal user may not
open. Install a udev rule once, then replug the cable:

```sh
echo 'SUBSYSTEM=="hidraw", ATTRS{idVendor}=="041e", ATTRS{idProduct}=="32b9", TAG+="uaccess"' \
  | sudo tee /etc/udev/rules.d/70-creative-xf1.rules
sudo udevadm control --reload && sudo udevadm trigger
```

## Building

```sh
bin/build     # cmake into build/
bin/test      # builds, then runs the tests offscreen
cmake --install build --prefix ~/.local   # adds it to the app launcher
```

Needs Qt 6 (base, declarative with Quick Controls and Shapes, svg), CMake, and a
C++17 compiler.
