# Creative XF1 control protocol

Not affiliated with Creative Technology Ltd.

This document describes the control protocol of the Creative XF1 speaker as
implemented by this app. It was worked out by observing the author's own speaker
over USB and Bluetooth, for interoperability. The official app is Creative Nexus.
Items are marked **confirmed** (verified on hardware) or **unknown** (not verified).
Use at your own risk; nothing here is endorsed by the vendor.

## Transports

| Transport | Details | Status |
|---|---|---|
| BLE (GATT) | Service `9e0976dc-9dc0-4340-b836-5b4c3d1bfe19`; TX (write) `9e0976dc-9dc0-4540-b836-5b4c3d1bfe19`; RX (notify) `9e0976dc-9dc0-4440-b836-5b4c3d1bfe19` | confirmed |
| USB HID | Interface with vendor Report ID 2 (usage page 0xFF01, 63 B in / 63 B out), exposed as `/dev/hidrawN` | confirmed |

Notes:
- No pairing or authentication is needed on either transport. The BLE link works
  alongside the A2DP audio connection.
- The speaker accepts one BLE control connection at a time; while this app holds
  it, the official app cannot connect.
- An unpaired BLE endpoint may disappear from BlueZ after disconnecting;
  re-discover it (LE scan) before reconnecting. `Device1.Disconnect` takes about
  2 s, so wait for it before reconnecting.
- USB: a report is `[0x02][frame][zero padding]`, 64 bytes including the Report ID.
  Reports with ID 1 (Consumer Control) must be ignored.

### Never touched

| Item | Why |
|---|---|
| BLE service `0xff12` (and its characteristics `ff13`/`ff14`/`ff15`) | Probably firmware update; the app never reads or writes it |
| HID Report ID `0xFD` (usage page 0xFF99) | Unknown, probably firmware/debug; never used |
| FId 5 (device reset) | Destructive |
| FId 49 op 4 (remote power action) | Powers the device on/off |

## Framing

All integers are little-endian.

```
5D | flags u8 | 00 | cmd u16 | seq u16 | len u16 | payload[len] | crc u16
```

- Header is 9 bytes, CRC 2 bytes: overhead 11 bytes per frame.
- `flags`: bit 0 = first fragment, bit 1 = last fragment. A single-frame
  message has `0x03`; fragments of a longer message are `0x01`, `0x00`..., `0x02`.
- CRC: CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflection) over the
  header and payload.
- `cmd` is the Feature ID (FId). The first u16 of the payload is the operation
  (`op`, a bit value).
- A response carries the same `cmd`, `seq` and `op` as the request.

### Fragmentation (confirmed, both directions, both transports)
- The maximum frame size is negotiated by the init command (below). Payload per
  fragment = max frame - 11.
- Each fragment has its own header, `len` and CRC; `seq` increases by 1 per
  fragment. The message payload is the concatenation of the fragment payloads.
- Sent messages are acknowledged once, after the last fragment.

### Init
`cmd 1`, empty payload -> response payload `u16 maxPacket`.
- BLE: 245. USB HID: 52 (63 B report minus 11 B overhead).

### ACK and errors
- Every SET is answered by `cmd 2`: `[FId u16][op u16][status u8]`. Status 0 = OK.
- A GET with an unsupported argument is answered by the same `cmd 2` ACK instead
  of a normal response, with status **0x82** (confirmed), e.g. `22 00 08 00 82`
  for FId 34 op 8 with an unsupported bit. A client must treat this ACK as the
  reply to the pending GET.

### Asynchronous events
After a state change the speaker sends a notification in the format of a GET
response, on the same RX channel (so request/response matching must key on
`cmd` + `op` and treat everything else as an event). Confirmed events:

| Trigger | Events |
|---|---|
| PEQ enable/preset/band SET | `cmd 16` (full op 4 or op 1) |
| Desktop mode SET | `cmd 32` (`02 00`, u32 0/1) and `cmd 34` (`10 00`, `20 00 00 00`, u32 value) |
| Volume or mute SET | `cmd 17` op 2 (level) / op 8 (mute), arriving after the ACK |
| Source change | see "Source changes" |

No event is sent when a SET leaves the state unchanged. Whether the speaker's
own buttons generate events is unknown.

## Feature IDs

`op` values are bit flags. "GET" ops return a payload starting with the op.

| FId | Function | Ops |
|---|---|---|
| 1 | Init / max packet | see above |
| 3 | Feature list | 1 GET: list of supported FIds with op masks |
| 4 | Device info | 1 GET count; 2 GET version (index u8); 4 GET serial (ASCII) |
| 5 | Device | 1 reset - **never sent** |
| 16 | Parametric EQ | 1 GET enable; 2 SET enable; 4 GET bands; 8 SET bands; 0x10 GET caps |
| 17 | Master volume | 1 GET range; 2 GET level; 4 SET level; 8 GET mute; 0x10 SET mute |
| 32 | Speaker config | 1 caps; 2 GET desk mode; 4 SET (not used) |
| 34 | Device features | 1 caps; 2 GET switches; 4 SET; 8 GET supported values; 0x10 GET current value; 0x20 SET one feature |
| 48 | Playback source | 1 GET supported (mask); 2 GET current |
| 49 | Remote control | 1 GET (two u32, meaning unknown); 4 action - **never sent** |
| 50 | Playback status | 2 GET |

The feature list reports FIds 1-5, 16, 17, 32, 34, 48, 49, 50 (confirmed).
Version string format is unknown; the serial is an ASCII string (not documented here).

### FId 16 - Parametric EQ

```
GET enable   req: 01 00            resp: 01 00 <u8 0|1>
SET enable   req: 02 00 <u8 0|1>   ACK
GET bands    req: 04 00            resp: 04 00 | f32 preamp | u8 n | n x band(16 B) | tail
SET bands    req: 08 00 | f32 preamp | u8 n | n x band(16 B) | tail      ACK
```

Band (16 bytes):
```
u8 index | f32 freq Hz | f32 gain dB | f32 Q | u16 filterType | u8 enabled
```

- A SET always writes all bands at once (confirmed; 190 B payload for 10 bands,
  fragmented on USB, one frame on BLE). There is no separate "select preset"
  command: choosing a preset is one SET with that preset's bands and tail.
- `n` is the device band count (10 on the XF1). A preset with fewer bands is
  padded with disabled bands (0 dB, peaking, Q 1.41); confirmed accepted.
- Filter types (bit values): 0x01 peaking, 0x02 high-pass, 0x04 low-pass,
  0x08 band-pass, 0x10 all-pass, 0x20 notch, 0x40 high shelf, 0x80 low shelf.
  The XF1 reports 0xD7 supported (no high-pass, no notch).
- After a SET the speaker sends a `cmd 16` event with the new full op 4 state.

#### Preset tail (confirmed)
Metadata appended after the bands, in both GET and SET:

```
uuid[16] (bytes in reversed order) | u8 nameLen | name ASCII
```

- Preset ids are UUIDs of the form `00000000-0000-1000-8000-00000000000N`;
  e.g. "Music" ends in `...02`, "Movies" in `...03`. Stored reversed, so Movies
  is `03 00 00 00 00 00 00 80 00 10 00 00 00 00 00 00 06 "Movies"`.
- A manual edit uses 16 zero bytes + `06 "Custom"`.
- **If a SET omits the tail, the speaker clears its stored preset name.**
  Always send a tail (the one read back, a preset's, or the Custom tail).
- The tail is supported only if the caps flag (below) says so.

#### Caps (op 0x10, confirmed layout)
Each parameter group is `max, min, step`. Byte offsets are within the payload
(including the 2-byte op):

| Offset | Content | XF1 values |
|---|---|---|
| 2 | preamp (f32 x3) | 12 / -12 / 0.1 |
| 14 | max band count n (u8) | 10 |
| 15 | frequency (f32 x3) | 20000 / 20 / 1 |
| 27 | gain (f32 x3) | 12 / -12 / 0.1 |
| 39 | Q (f32 x3) | 10 / 0.01 / 0.01 |
| 51 | supported filter mask (u16) | 0xD7 |
| 53 | flags (u16): bit 0 = preset names/tail supported | bit 0 set |

### FId 17 - Master volume

```
GET range  req: 01 00   resp: 01 00 | u8 max | u8 min | u8 step
GET level  req: 02 00   resp: 02 00 | u8 level
SET level  req: 04 00 | u8 level      ACK
GET mute   req: 08 00   resp: 08 00 | u8 0|1
SET mute   req: 10 00 | u8 0|1        ACK
```

- Range and level are **per source** and remembered per source (confirmed):
  Bluetooth max 16, USB max 32 (field order max/min/step is likely, min 0, step 1).
  It depends on the active source, not on the transport used for control.
- Reading the level immediately after a source-change event may return the old
  value; use the level the speaker pushes itself.

### FId 32 / FId 34 - Desk mode and device features

FId 34 groups device features by bit: 0x01 tone prompt, 0x02 LDAC, 0x04 firmware
update gating timeout (ms, read-only), 0x08 standby, 0x10 LED auto-off,
0x20 desktop mode.

```
GET caps            34/01 -> three u32 [switch bits][valued bits][read-only bits]
GET switches        34/02
GET supported mask  34/08  req: 08 00 | u32 bit     (0x82 if bit unsupported)
GET current value   34/10  req: 10 00 | u32 bit
SET one feature     34/20  req: 20 00 | u32 bit | u32 value      ACK
```

Desktop mode (bit 0x20) values (confirmed):

| Value | Meaning |
|---|---|
| 1 | Off (speakers on stands away from walls, or neutral start for custom EQ) |
| 2 | Desktop Mode 1 (larger desks or close to a wall) |
| 4 | Desktop Mode 2 (smaller desks or away from walls; fuller bass) |

FId 32 is a binary view of the same setting: 0 for Off, 1 for modes 1 and 2.
The app writes via `34/0x20` only; FId 32 op 4 is untested. A SET yields ACK 0
and two events (`cmd 32`, `cmd 34`).

Other bits (e.g. LDAC) are not written by the app: changing LDAC drops the
audio connection.

### FId 48 - Playback source
- `48/1` supported mask (7 on XF1); `48/2` current source as u32:
  1 = Bluetooth, 2 = USB, 4 = AUX.

### FId 50 - Playback status
```
02 00 | u32 source | u16 capabilities | u16 availabilities |
u32 sampleRate Hz | u8 bitDepth | u8 ? | u8 ?
```
- Confirmed from observed events: source field, sample rate (e.g. 48000, 96000),
  bit depth (e.g. 16, 24); all zeros when nothing plays. The last two bytes
  (observed `01 01`) are unknown (codec? channels?).

## Source changes (confirmed)

The speaker pushes the new state itself; no need to poll.

- Plugging in USB (Bluetooth -> USB): `cmd 48` (`02 00`, u32 2), then
  `cmd 17` range, `cmd 17` level, then `cmd 50`.
- Unplugging (USB -> Bluetooth): **no `cmd 48` event**. A `cmd 50` with the old
  source and zeros (stop), then `cmd 17` range, `cmd 17` level, `cmd 50` with
  source 1.
- So track the source from both `48/2` and the first field of `50/2`.

## Persistence (confirmed)
PEQ (including the preset tail) and desktop mode are stored in non-volatile
memory: they survive a power-button cycle and a full power cut. The app need not
re-send them at startup. Volume is remembered per source.

## App safety policy
Every outgoing frame passes one check. The app refuses (never transmits):
- FId 5, FId 49 op 4, anything on Report ID 0xFD or BLE service 0xff12;
- any GET not on a read allowlist (3/1, 4/1, 4/2, 4/4, 16/1, 16/4, 16/0x10,
  17/1, 17/2, 17/8, 32/1, 32/2, 34/1, 34/2, 34/8, 34/0x10, 48/1, 48/2, 49/1, 50/2);
- any SET outside this allowlist:

| SET | Validation |
|---|---|
| 16/2 PEQ enable | value 0 or 1 |
| 16/8 PEQ bands | band count matches length, n <= 32 |
| 17/4 volume | 3-byte payload |
| 17/0x10 mute | value 0 or 1 |
| 34/0x20 desktop mode | feature bit 0x20 only; value 1, 2 or 4 |

## Open questions
- FId 49 op 1: meaning of its two u32 fields (observed `1, 0`).
- FId 50: the last two bytes; exact unit/meaning of capabilities and availabilities.
- FId 4 op 2: firmware version byte format.
- FId 17 op 1: field order (max/min/step presumed from observed values only).
- Whether button presses on the speaker or changes from another client emit events.
- FId 32 op 4: which mode value 1 selects.
- Remaining bytes of FId 3 op masks and FId 34 caps beyond what is listed.
