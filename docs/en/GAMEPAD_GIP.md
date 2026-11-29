# Xbox One USB pads: the `gip.mlplug` plugin

*[Versión en español](../MANDOS_GIP.md)*

Document version: 0.3.33. It explains how the `gip.mlplug` plugin talks to a wired Xbox One pad and why it is built the way it is. **None of this is built with vbcc or tested on the Amiga**, except what is expressly said to have been checked with a real pad.

## 1. What it is and what it covers

- Plugin of class `MLMK_Pad` (pads; API 1.13) called `gip`: `gip.mlplug`.
- It speaks **GIP** (Gaming Input Protocol, documented by Microsoft in MS-GIPUSB, September 2024) **over wired USB**: Xbox One (including model 1537), Xbox One S/X, Xbox Series and third-party pads that present the GIP interface (class 255, subclass 71, protocol 208) and send the standard input report (command 0x20).
- **Out of scope:** Xbox 360 (another protocol, `arosx`, section 8), wireless pads with Microsoft's adapter, Bluetooth, wheels, guitars, pedals, headsets and audio, authentication (command 0x06) and the commands not mentioned here.

## 2. How the device is reached (Neptune/Poseidon)

According to `neptune.library/neptune.sfd`, `docs/neptune.doc` and `classes/arosx/arosx.class.c` (Neptune 6.3):

1. `OpenLibrary("neptune.library")`. All access to a device requires an "application binding" (`psdClaimAppBinding`).
2. Search: with `psdLockReadPBase()`, walk with `psdFindDevice(NULL, ...)` / `psdGetNextDevice` and look at interfaces with `psdFindInterface` (class, subclass, protocol); `psdUnlockPBase()` when done.
3. Claim: `psdClaimAppBindingA` with `ABA_Device` and `ABA_ReleaseHook`. **The hook is mandatory.**
4. Pipes: `psdAllocPipe(pd, msgport, pep)` for the interrupt input endpoint (IN) and the output one (OUT); `psdAllocPipe(pd, mp, NULL)` for control (EP0).
5. Input without waiting: `psdSendPipe(pp, buf, len)` starts the transfer and returns at once; `psdCheckPipe(pp)` says whether it has finished without blocking; `psdGetPipeError`/`psdGetPipeActual` give the error and the bytes. Never `psdDoPipe` on the input endpoint (it keeps waiting for data).
6. Closing: `psdAbortPipe` + `psdWaitPipe` + `psdFreePipe` and `psdReleaseAppBinding`. If it is unplugged with open pipes, Neptune answers `IOERR_ABORTED` and does not release until the last pipe is closed.

### The hook and the "no callbacks" rule

Plugins create no tasks and leave no callbacks. Neptune forces a `struct Hook` to be handed over, which **its own task** calls on unplugging. Minimal exception, documented in `PLUGIN_API.md`: the hook only writes `Gone = TRUE` into the plugin's structure and nothing else (it does not release, does not call the stack, does not signal). Everything else (aborting, releasing, telling the program about the removal) is done by `MLI_Poll` from the main task. The hook must live as long as the binding. The `MsgPort`s of `psdAllocPipe` are created with `CreateMsgPort` **without** asking for a signal (`psdCheckPipe` is enough).

## 3. The GIP protocol (what is used)

Source: MS-GIPUSB (Microsoft, 26.09.2024). No code is copied from the Linux drivers `xone` and `xpad` (GPL-2.0): only format data has been taken from them where Microsoft's document does not have it. Microsoft's document **does not include** the tables of *Protocol Control* (ACK) or *Guide Button Status* (0x07): those two points come from `xone`/`xpad` and from tests with the pad.

### 3.1 USB interface and header

- Data interface no. 0: class 0xFF, subclass 0x47, protocol 0xD0, one **interrupt IN** endpoint and one **interrupt OUT**, 64-byte packets, polling up to 4 ms.
- Header: `type (1)` · `flags (1)`: bit 7 Fragment, bit 6 InitFrag, bit 5 System, bit 4 ACME (asks for ACK), bits 2:0 expansion index (0 = the pad) · `sequence (1)` (1 to 255; 0 is reserved) · `length` (1 byte; if bit 7 is set it takes more bytes, section 9).
- Several messages may travel in one transfer ("coalesced").

### 3.2 Messages used

| Type | Direction | What |
|---|---|---|
| 0x02 Hello | pad → host | Every 500 ms until the host answers; 28-byte payload (DeviceID, VID, PID, versions). It is the only message a newly connected pad sends. |
| 0x05 Set Device State | host → pad | `05 20 seq 01 00` = **Start**: the pad becomes active and starts sending input. |
| 0x20 Gamepad Input | pad → host | Input report (3.3). |
| 0x07 Guide Button Status | pad → host | Guide button: bit 0 of the first payload byte = pressed. |
| 0x01 Protocol Control (ACK) | host → pad | For fragmented messages or ones that ask for ACK (section 9). |
| 0x09 rumble | host → pad | Section 7. |
| 0x0A LED | host → pad | Section 10. |

The host answers Hello with a metadata request or directly with Start; the plugin uses Start. If Neptune enumerated the pad before the plugin claimed the interface, the Hello has already passed and does not come back: that is why the plugin sends *Start* right after opening, without waiting for the Hello, and repeats it every 500 ms during `Open`'s wait (up to 3 times) while no message has arrived. A later Hello triggers another Start.

### 3.3 Standard input report (14-byte payload, 18-byte packet)

| Packet offset | Field |
|---|---|
| 0–3 | header (0x20, flags 0x00, sequence, 0x0E) |
| 4 | low buttons: **0x80 Y, 0x40 X, 0x20 B, 0x10 A, 0x08 View, 0x04 Menu**, 0x02 Keep Alive, 0x01 reserved |
| 5 | high buttons: **0x80 right stick click, 0x40 left stick click, 0x20 RB, 0x10 LB, 0x08 d-pad right, 0x04 left, 0x02 down, 0x01 up** |
| 6–7 / 8–9 | left / right trigger, u16 little-endian, **0–1023** |
| 10–11, 12–13 | left stick X, Y: i16 LE, −32768 to +32767 |
| 14–15, 16–17 | right stick X, Y |

Microsoft's document does not say whether up is positive in Y: it is taken as XInput (up = positive, what `MLInputPad` wants) with a constant `GIPM_Y_INVERT` to change it. Manufacturer data may follow the 14 bytes: it is ignored. Conversion: trigger `u10 → u8` with `v >> 2`; Menu → Start, View → Back; Guide goes through message 0x07 and is attached to `MLIP_Guide`. The d-pad mode (`input.padstick`) is applied by the program, not by the plugin.

## 4. Pure logic (`gip_map.h`, tested on the PC)

No calls to Neptune; only bytes in and structures out:

- `gip_next_msg(buf, len, &msg)`: validates the length and returns command, options, sequence, length and bytes consumed. A cut-off message, or one whose length is greater than what was received, is discarded.
- `gip_build_ack(...)`, `gip_build_power_on(...)`, `gip_build_rumble4(...)`, `gip_build_metadata_req(...)`: build the outgoing packets.
- `gip_input_to_pad(payload, len, &MLInputPad)`: report 0x20 → `MLIP_*` buttons, triggers 0–255, sticks. A length under 14 is discarded (it never reads outside).
- `gip_virtual_key(payload, len, &guide)`: 0x07 → Guide pressed or released.

The tests (`make hostgip`) use byte vectors built by hand from these tables: they **test the code, not the protocol**; the test of the protocol is the real pad.

## 5. The plugin (`gip_plugin.c`)

- It opens `neptune.library` (6.x or later; if it is not there, `MLERR_NODEVICE`). The calls to Neptune are written by hand from `neptune.sfd` in `gip_calls.h`.
- `OpenTagList`: looks for GIP interfaces, claims the devices (up to 4), reserves IN and OUT pipes and sends the power-on. `MLIA_PadCount` = claimed pads that have already sent a Hello (up to ~1.5 s is waited in `Open`, without a task, with `psdCheckPipe` and a short `psdDelayMS`). The search is a separate function, `attach_new`, which also runs in `Poll` once a second for pads plugged in later.
- `Poll` (every 8 ms, `MLIA_PollMs`): for each pad, if `Gone` → abort, close and report the removal; if the input read has finished → process the messages (ACKs go out with `psdSendPipe` on the OUT pipe, without waiting) and start the read again. No blocking I/O on the hot path.
- Both interrupt pipes are created with `PPA_AllowRuntPackets = TRUE`. Without that flag Neptune gives `UHIOERR_RUNTPACKET` to every read that returns less than requested, and GIP sends packets of 5 to 18 bytes read with a 64-byte buffer: every short report would be thrown away as an error.
- `Close`: aborts and waits for each pipe and releases bindings and pipes. It is the only place that blocks. The port is switched to `PA_SIGNAL` just before aborting, because `psdAbortPipe` and `psdWaitPipe` wait with `Wait()` and `ReplyMsg` on a `PA_IGNORE` port gives no signal. Then each pipe is polled with `psdCheckPipe` every 10 ms, at most 500 ms; if a pipe does not finish, neither its buffer nor its port is released (a small leak is better than releasing memory the controller can still write to).
- `Index` = pad slot (0–3), stable while it is connected.

## 6. What is still unchecked

1. What happens on unplugging with the hook, and whether `psdClaimAppBinding` fails because another class already has the device (no Neptune class recognises GIP, but `hid` or `rawwrap` might try).
2. The direction of Y on the sticks and the real maximum value of the triggers on other pads.
3. Whether the Guide report has to be acknowledged (ACK) on other models (section 3.2).
4. The cost of `psdCheckPipe` every 8 ms on Emu68's 68k.
5. That Neptune lets a newly plugged device be claimed from `Poll` without waiting for it to finish configuring (if the interface does not appear yet, the next search finds it).

## 7. Rumble

`ConnListenerRumble(number, low, high)` (16 bits each) arrives on the core's thread; it is stored in a per-pad structure and `MLI_Rumble` delivers it from the main task. In GIP it is the *Direct Motor Command* (MS-GIPUSB 3.1.5.6.1): packet `09 00 seq 09` and a 9-byte payload: `00` (command), motor map (bit 0 right rumble, bit 1 left, bit 2 right impulse, bit 3 left impulse), four levels **0–100 %** (left impulse, right impulse, left rumble, right rumble), duration (1–255, steps of 10 ms; 0 cancels everything), delay and repetitions.

Plan: low frequency → left rumble, high → right (`v * 100 / 65535`), maximum duration (2.55 s) and a resend every 2 s while the level is not 0. With all levels at 0 the duration is 0 (cancel). When the session closes, the motor stops by itself when the last command expires (≤ 2.55 s). `LI_CCAP_RUMBLE` is not declared on the pad's arrival.

### 7.1 Triggers and mask `0F`

With an Xbox One 045e:02d1 pad, sending rumble commands and watching which motor moves:

- Masks `01` (right) and `02` (left): the grip motors vibrate.
- Mask `08`: the left trigger vibrates. **Mask `04`: the right trigger does not vibrate.** With `0C` or `0F` both do. The cause is not known (hypothesis: the firmware requires both trigger bits at once).
- `xone` always uses mask `0F` and leaves the triggers at 0.

That is why **every rumble command of the plugin carries mask `0F` and the four levels** (`gip_build_rumble4`).

API 1.31: **optional** function `MLI_RumbleTriggers(input, pad, left, right)` at position 19 (-138; 0 to 65535 each level). Plugins with the 18-position table do not have it: the program only calls it if `ApiMinor >= 31` and `lib_NegSize >= (4 + 19) * 6`, and only then declares `LI_CCAP_TRIGGER_RUMBLE` on the pad's arrival.

### 7.2 The pad accepts rumble after a fresh plug-in

A pad that was already running (without Hello) ignores rumble for a while; the plugin resends the command every 2 s and ends up working. `psdResetDevice` (the equivalent of xone's `usb_reset_device`) is not used: in tests it gave a Guru (80000004).

## 8. Noted, not done

- **`arosx.mlplug`** (Xbox 360): `arosx.library` delivers a complete `struct AROSX_GAMEPAD` (buttons equal to the core's, triggers 0–255, 16-bit sticks) and warns through a `MsgPort` (`AROSX_AddEventHandler`). It fits almost one to one into `MLInputPad`; the messages would be read in `Poll`, without a task or callback. Unchecked.
- Pads of other families, Bluetooth, headset audio.

## 9. Full header, fragments and ACK

What arrives today always fits in one packet: Hello (command 0x02, 28-byte payload), Status (0x03, 4-byte payload) and report (0x20, 14-byte payload). None carries ACME, fragments or a length of more than one byte. The **Metadata** answer (command 0x04; the host asks for it with `04 20 seq 00`), on the other hand, is long and fragmented. The plugin does not ask for it.

Format (MS-GIPUSB 2.2.10, 2.2.10.4, 3.1.5.2, 3.1.5.5.4; `xone` agrees):

| Field | Rule |
|---|---|
| Payload length and TLO | 7-bit integers per byte, low first; bit 7 = "another byte follows"; at most 4 bytes |
| Fragment (bit 7) | the TLO field follows the length |
| InitFrag (bit 6) | TLO = **total** length (first fragment); without it, TLO = the fragment's **offset** |
| ACME (bit 4) | the first and last fragments ask for ACK; those in between, normally not |
| Close | `04 A0 seq 00` + TLO = total length: payload fragment 0 at offset = total ("Metadata Complete") |
| Header towards the pad | even length (padded with the extension); towards the host it may be odd: when reading, no padding is assumed |

**ACK** (command 0x01, 9-byte payload; Microsoft's document gives the size and that the first byte is the control code, the rest comes from `xone`): `[0]` 0, `[1]` command acknowledged, `[2]` flags of the reply (System + expansion index; not those of the acknowledged message), `[3..4]` bytes received in a row (little endian), `[5..6]` 0, `[7..8]` bytes missing (little endian; 0 without fragments). ACK header: `01`, System, **the same sequence as the acknowledged message**. The first fragment, the last and those with ACME are acknowledged; an out-of-order fragment is discarded and answered with what was received in a row. According to `xpad`, the Xbox One S requires the Guide report to be acknowledged when its flags byte is 0x30, or it resends it endlessly.

**Guide** (command 0x07, 2-byte payload): `[0]` pressed/released, `[1]` virtual key code 0x5B. The plugin reads only `[0]` bit 0.

Besides `gip_next_msg()` (the one the plugin uses), `gip_map.h` has `gip_varint`, `gip_next_msg_x` (variable length and TLO) and `struct GipAsm`/`gip_asm_feed` (fragment reassembly, with a limit of 1024 bytes per message; it discards what arrives out of order or of another sequence or command). `test_gipmap` has 110 checks, with negative controls and a pass under AddressSanitizer/UBSan. **The plugin does not yet ask for Metadata, does not reassemble and does not send ACK**: this logic is a base for a future option that asks for Metadata and dumps the bytes to the log.

## 10. Xbox button LED

The Metadata of a 045e:02d1 pad (190 bytes, fragmented, with ACK of the first and last fragments) declares that the pad **accepts** commands 1, 4, 5, 6 and **10** (LED) and **sends** 1, 2, 3, 4, 6 and 7 (Guide). The LED command of MS-GIPUSB 3.1.5.5.7, `0A 20 seq 03 | 00 pattern intensity` (no ACK), works on that pad: pattern 0 turns off, 1 turns on, 2 blinks, and the intensity (0 to 47) changes the brightness. The state persists when the program lets go of the pad.

The plugin does not touch the LED unless the environment variable `MLGIPLED` exists:

| Value | Effect |
|---|---|
| (no variable) | No LED command is sent. |
| `off` | After each Start, LED off. |
| `1` to `47` | After each Start, LED on with that intensity. |
| anything else | Ignored. |

When closing a pad whose LED the plugin touched, one last command is sent: on with intensity 20 (`GIPM_LED_RESTORE_LEVEL`), waiting up to 200 ms. **The factory intensity is not known**; 20 is the one that was tried. If the pad is unplugged or the program dies, there is no closing command. It is an environment variable and not a preference because the pad plugin class does not yet receive options from the program.
