# Pads: design

*[Versión en español](../MANDOS.md)*

Document version: 0.3.33. It describes how the program and the pad plugins make a pad connected to the Amiga appear on the server as an Xbox pad. **None of this is built with vbcc or tested on the Amiga** except what is expressly said. What could not be checked is marked **(UNVERIFIED)**. The plugin for Xbox One pads over USB has its own document: [GAMEPAD_GIP.md](GAMEPAD_GIP.md).

## 1. What is wanted

That a pad connected to the Amiga appears on the server (Sunshine) as an Xbox pad and can be played with, without touching the keyboard or mouse. Parts:

| Part | What |
|---|---|
| **K3a** | The **program**: translate pad events, send them to the core, keep the pad mask and open pad plugins. |
| **K3b** | `lowlevel.mlplug`: the Amiga's joystick ports and the USB pads that the Neptune/Poseidon stack publishes through `lowlevel.library` (section 4). |
| **K3c** | **Direct USB** pad plugins (Xbox One through GIP: [GAMEPAD_GIP.md](GAMEPAD_GIP.md); Xbox 360 through `arosx.library`, section 6) and **rumble**. |

## 2. What the core says (`Limelight.h` of moonlight-common-c and Moonlight Embedded 2.7.1)

- `LiSendMultiControllerEvent(uint8 number, uint16 activeMask, int buttons, uchar triggerL, uchar triggerR, short leftX, leftY, rightX, rightY)`: `number` 0 to 15 with Sunshine (0 to 3 with GFE); `activeMask` carries one bit per present pad. **Removing a pad** = an empty event with its bit at 0 in the mask.
- `LiSendControllerArrivalEvent(uint8 number, uint16 mask, uint8 type, uint32 supportedButtons, uint16 capabilities)`: it is the **recommended** way to announce a new pad. If the server does not support it, the core turns it into an empty event. Types: `LI_CTYPE_XBOX` (1) etc.; capabilities: `LI_CCAP_ANALOG_TRIGGERS` (1), `LI_CCAP_RUMBLE` (2)...
- Buttons: `A_FLAG` 0x1000, `B_FLAG` 0x2000, `X_FLAG` 0x4000, `Y_FLAG` 0x8000, `UP_FLAG` 1, `DOWN_FLAG` 2, `LEFT_FLAG` 4, `RIGHT_FLAG` 8, `LB_FLAG` 0x100, `RB_FLAG` 0x200, `PLAY_FLAG` 0x10, `BACK_FLAG` 0x20, `LS_CLK_FLAG` 0x40, `RS_CLK_FLAG` 0x80, `SPECIAL_FLAG` 0x400.
- Moonlight Embedded (`main.c`, `evdev.c`): (1) **before `/launch`** it counts the pads and sends `gcmap`/`remoteControllersBitmap` with one bit per pad (`1`, `3`, `7`...); (2) on a pad's first change it assigns it **the first free number**, sends the arrival and then the state; (3) it only sends state when something changes; (4) on disconnect it sends the empty event with the bit at 0.
- `MLInputPad`, `MLIT_Pad` and `MLIT_PadArrival` are in `input_plugin.h` (Xbox-like format: `MLIP_*` buttons, triggers 0 to 255, sticks −32768 to 32767).

## 3. The program

### 3.1 Pad plugins

- Preference **`module.pad`** (`MLPID_ModulePad` = **54**, text): short name of the pad plugin (`lowlevel`, `gip`...). `auto` (the default) = **all** the plugins of class `MLMK_Pad` (section 3.8); `off`/`none` = no pads. In `Moonlight`: `PAD/K`.
- `input.viewonly` ("do not send keyboard, mouse or pads") also switches the pads off.
- A pad plugin has the same interface as `intuition.mlplug` (input class, see `INTERFACES.md`). **API 1.11:** `MLIA_Window` stops being mandatory for pad plugins. `MLI_GetAttr` defines two read-only attributes: `MLIA_PadCount` (`MLIA_Base + 5`; pads present now) and `MLIA_PollMs` (`MLIA_Base + 6`; every how many milliseconds `MLI_Poll` has to be called; 0 = the plugin warns by signal, like `intuition`). A plugin that does not know them gives `MLERR_UNSUPPORTED` and the program treats it as "no pads".
- The plugin **creates no tasks or callbacks**; it only runs when the program calls `MLI_Poll()`.

### 3.2 Order in the session

1. **Before `/launch`**: the pad plugin is opened (without a window), `MLIA_PadCount` is read and `lp.gamepadMask` is computed (one bit per pad, from bit 0). If there is no plugin or it does not open: mask 0, a warning, and the stream goes on without pads.
2. With the stream running (alongside `OpenInput()`): the arrival of each present pad is sent.
3. In the loop: the program calls the pad plugin's `MLI_Poll()` when due (3.4) and sends each event at once (no queue or cushion).
4. On closing: the removal of each pad is sent and the plugin is closed **before** the video (like `intuition`).

### 3.3 Translation (pure module `src/stream/padmap.c`, tested on the PC)

| Event | Call |
|---|---|
| `MLIT_PadArrival` present | assigns the **first free number** (0 to 15) to the plugin's `Index`, sets its bit in the mask and calls `LiSendControllerArrivalEvent(number, mask, LI_CTYPE_XBOX, supportedButtons, capabilities)` |
| `MLIT_Pad` | `LiSendMultiControllerEvent(number, mask, buttons, triggerL, triggerR, leftX, leftY, rightX, rightY)` with the `MLIP_*` converted to `*_FLAG` one by one |
| `MLIT_PadArrival` absent | clears the bit and sends the empty event; frees the number |

- An unknown `Index` in `MLIT_Pad` is treated as an implicit arrival (as Moonlight Embedded does).
- If there are already 16 pads, the new one is discarded with a warning. At the end they are counted (`Mandos:`).
- `MLIP_*` → `*_FLAG`: A, B, X, Y, Up, Down, Left, Right, Start→`PLAY_FLAG`, Back→`BACK_FLAG`, LeftShoulder→`LB_FLAG`, RightShoulder→`RB_FLAG`, LeftStick→`LS_CLK_FLAG`, RightStick→`RS_CLK_FLAG`, Guide→`SPECIAL_FLAG`.
- `supportedButtons` and `capabilities` of the arrival: **today those of an Xbox pad without analog triggers or rumble are sent** (`supportedButtons` = A, B, X, Y, d-pad, Start, Back, shoulders, stick clicks; `capabilities` = 0), unless the plugin declares trigger rumble (API 1.31, see `GAMEPAD_GIP.md`).
- **Option `input.padstick`** (`MLPID_InputPadStick` = **32**, option `dpad`/`left`/`both`, `dpad` by default): many PC games do not work with the d-pad. `dpad` = the direction goes only to the d-pad, `left` = only to the left stick (±32767), `both` = to both. It is applied in `padmap.c` and **only when the axis's stick is at rest** (value 0): if the pad has a real analog stick, that one rules. It is decided in the program, not in the plugin, so that it works with any pad.

#### 3.3.1 Stick dead zone

With an Xbox One pad at rest the sticks give between ±600 and ±1100 out of 32767 (2 to 3 %) and, when let go, take 15 to 30 reads to settle. Without a dead zone the value would pass to the server as it is, and the server would receive it as a state change every time the noise wobbled. The dead zone is in `padmap.c`, once for all plugins:

- **Option `input.paddead`** (`MLPID_InputPadDead` = **33**, number 0 to 50, **8** by default): percentage of the travel (32767) that is ignored. **0 = disabled**: the value passes as it is. It applies to both sticks.
- **Radial with rescaling** (Microsoft, *Getting Started With XInput*, and J. Sutphin, *Doing Thumbstick Dead Zones Right*): the **magnitude of the vector** (x, y) is looked at, not each axis separately, so as not to cut the diagonals. With `dz` = threshold in units of 32767: if `x² + y² <= dz²` the output is (0, 0). Otherwise, with `m` = √(x² + y²) (integer, rounded down) and `m'` = (m − dz)·32767 / (32767 − dz), the output is (x·m'/m, y·m'/m) rounded, **with no jump** when crossing the threshold (m = dz gives 0). The direction is preserved. Each component is limited to −32768 to 32767.
- **No floating point and no root at rest**: the usual case (stick inside the zone) is two multiplications and a comparison; the root is only computed outside the zone (32-bit integer root, bitwise algorithm). `x² + y²` fits in 32 unsigned bits (maximum 2·32768² = 2³¹). The products are done in `unsigned long` with the sign kept apart: maximum |x|·m' ≈ 2·10⁹ (< 2³²). No I/O or memory allocation.
- **Order**: the dead zone is applied **before** the `input.padstick` rule, which only substitutes the d-pad when the axis is at 0. It does not touch triggers or buttons.
- **Good side effect**: rest noise no longer changes the state, so `ML_PadMapEvent` stops sending an event to the server for every wobble (counter `Repeated`).
- **8 % by default**: the measured rest is 3 %, and XInput's 24 % and 26.5 % (7849 and 8689) are the zone that Windows games already apply on their own; this one is previous and does not replace them (they add up without problem because the output starts at 0). Raising it is for whoever has a worn pad.
- `padmap.c` offers `ML_PadDeadZone(&x, &y, dzRaw)` (pure, the one the PC tests) and `ML_PadMapSetDeadZone(m, pct)` (pct outside 0 to 50 is clamped).
- Precision: the integer root rounds down, so the output differs from the floating-point one by **3 units of 32767 at most** (0.01 %); checked on the PC with 384 000 points and six thresholds against a reference using `hypot`.
- Tests on the PC (`test_padmap`): rest → 0, just at the threshold → 0, continuity, maximum → 32767/−32768 on the four axes, the diagonal keeps its angle, square corner limited, 0 % = direct pass, and rest noise generates no new states.

### 3.4 When the pad plugin's `MLI_Poll()` is called

`lowlevel.library` **does not warn**: the port has to be read. With `MLIA_PollMs` > 0 the program arms a timer with that period and calls `Poll` on each notice. `lowlevel` and `gip` ask for **8 ms** (125 reads per second, about 4 ms of average pad latency; `ReadJoyPort` only reads registers). It is the only delay on this path and it is the size of a refresh, not a cushion. The plugin only returns an `MLIT_Pad` **when the state changed**. The main task's `Wait` deadline is `min(HOUSEKEEP_MS, MLIA_PollMs)` and the pad plugin's `Poll` runs on every turn of the loop.

### 3.5 Tools and output

- `module.pad`; `Moonlight`: `PAD/K`; final line `Mandos: N present, M events sent, K rejected by the core`.

### 3.6 Tests

On the PC: `test_padmap` (number assignment, mask, arrival/removal, button map, `padstick`, saturations, dead zone 3.3.1). On the Amiga: not built or tested.

### 3.7 A class of its own for pads (API 1.13)

**Problem it solves:** with `module.input` empty, the program chose "the highest-priority plugin" of class `MLMK_Input`; on a tie (`ML_PRIORITY_SOFTWARE` all three) the first one the file system lists wins. With `lowlevel` and `gip` in the same class, if a pad plugin came out the session opened it as keyboard and mouse: it opened fine, but read neither.

**Design:**
- New class `MLMK_Pad` = 5 (`include/moonlight/types.h`), with **the same 18-position table, the same functions and the same tags** as `MLMK_Input` (`input_plugin.h`, `sfd/mlinput.sfd`). Only `MLPlugInfo.Kind` changes.
- `lowlevel.mlplug` and `gip.mlplug` declare `Kind = MLMK_Pad`; `intuition.mlplug` stays in `MLMK_Input`.
- The program opens keyboard and mouse with `PLG_Open(MLMK_Input, ...)` and pads with `PLG_Open(MLMK_Pad, ...)`. A plugin of one class can **never** be chosen for the other, whatever its priority.
- `module.input` = `auto` chooses the highest-priority one **among keyboard and mouse ones**; `module.pad` = `off` means no pads.
- `min_positions` (`src/plugin.c`) asks 18 positions of `MLMK_Pad`, like `MLMK_Input`.
- Compatibility: a pad plugin made with API 1.12 (class 3) is **no longer** found as a pad plugin: it has to be rebuilt.

### 3.8 Several pad plugins at once and hot switching

**What is wanted:** to be able to use at once a pad through `lowlevel` (the Amiga's ports and Neptune's HID pads) and one through `gip` (Xbox One), to start **without** the pad plugged in and to plug it in or change it with the stream running, without touching the preferences.

**Preference.** `module.pad` is **`auto` by default**. A name opens only that plugin; `off` = no pads.

**`auto` = all.** For pads, `auto` opens **all** the plugins of class `MLMK_Pad` that open (up to 4, in `PLG_List`'s alphabetical order). Those that do not open (e.g. `gip` without `neptune.library`) are skipped with a warning and do not stop the session.

**Session (`session.c`).**
- Each open plugin is a **source** with its own handler; the signal is a single one (`PadSigBit`, shared: a plugin that warns by signal gives it on the same bit).
- Before `/launch`: mask = sum of the `MLIA_PadCount` of all the sources (capped at `ML_PM_MAX`). With 0 pads the session goes on the same and **keeps polling**: a pad that arrives later is announced to the server as an arrival (`LiSendControllerArrivalEvent`, section 3.3).
- Each event's `Index` is composed before passing it to `padmap.c`: `(source << 8) | plugin Index`. `padmap.c` does not change: it already hands out the first free number by `PluginIndex` (16 bits). That way two plugins with a "pad 0" do not clash.
- Polling pace: the `min` of the non-zero `MLIA_PollMs`; the `Poll` of **all** the sources runs on every turn.
- On closing: removal of all present pads and closing of all the sources before the video.

**`lowlevel.mlplug`:** `ReadJoyPort` is read on every `Poll` and the plugin delivers `MLIT_PadArrival` when a port is plugged and unplugged (section 4).

**`gip.mlplug`:** hot search in `Poll`, once a second and only if a slot is free (see `GAMEPAD_GIP.md`, section 5). **UNVERIFIED** on the Amiga: that Neptune lets a newly plugged device be claimed from `Poll` without waiting for it to finish configuring.

**API:** `MLIA_PadCount` says the pads **at opening**; those after arrive only as events.

**Tests.** On the PC: `test_padmap` with two sources (composed indexes: two "pad 0" of different sources get different numbers; the removal of one does not touch the other).

**Noted:** a `hid.mlplug` of its own (HID descriptor parser and claiming the interface that `hid.class` already has) and a separate "Pads" page in the interface.

## 4. `lowlevel.mlplug`

Sources: `lowlevel.doc` and `libraries/lowlevel.h` of the NDK 3.2, and from **Neptune** (`rondoval/neptune-usb-stack`, version 6.3): `README.md`, `include/libraries/lowlevel_ext.h` (extension by Chris Hodges) and `docs/lowlevel.doc.patch`.

### 4.1 What `lowlevel.library` sees

- The Amiga's ports 0 to 3 (joystick, CD32 pad, mouse) **and**, with Neptune/Poseidon, **the USB pads that its HID class recognises** (Neptune's `README` says that with a `lowlevel.library` older than 40.27 "pads have no analog stick or rumble, but keep working as a joystick and CD32 pad").
- Digital reading: `ReadJoyPort(0..3)`; `JP_TYPE_GAMECTLR`/`JOYSTK`/`MOUSE`/`UNKNOWN`/`NOTAVAIL`; buttons `JPF_BUTTON_RED/BLUE/GREEN/YELLOW/FORWARD/REVERSE/PLAY` and direction. **There are only 7 buttons and the direction**: Back, stick clicks and Guide do not arrive this way (AROS's documentation says `ReadJoyPort` ignores buttons 8 to 12; **UNVERIFIED in Neptune**).
- Analog extension (Neptune's `lowlevel_ext.h`): `ReadJoyPort(port + JP_ANALOGUE_PORT_MAGIC)` (`1<<16`) returns `JP_TYPE_ANALOGUE` with **two unsigned 8-bit axes** (`JP_XAXIS_MASK` `255<<0`, `JP_YAXIS_MASK` `255<<8`), "not necessarily centred at 128", plus the same 7 buttons. It is **a single stick**. If the HID class is not loaded, it returns `JP_TYPE_NOTAVAIL`. It needs `lowlevel.library` 40.27 or later.
- Rumble (not used): `SetJoyPortAttrs` with `SJA_RumbleSetSlowMotor` (`SJA_Dummy+100`), `SJA_RumbleSetFastMotor` (`+101`), `SJA_RumbleOff` (`+102`).

### 4.2 What the plugin does

- It opens `lowlevel.library` (V40). **It only calls `ReadJoyPort`** (with and without `JP_ANALOGUE_PORT_MAGIC`); it installs no interrupts (`AddKBInt`, `AddVBlankInt`, `AddTimerInt` are left out) and **does not call `SetJoyPortAttrs`** (it does not force types on a port that may have the mouse). The autodoc says `ReadJoyPort` can only be run by **one task at a time** and that the first call per port acquires resources (it has to be called from a task or process, not from an interrupt): it is always called from the main task, in `Open` and in `Poll`.
- **The mouse is ignored.** Only `JP_TYPE_GAMECTLR` and `JP_TYPE_JOYSTK` count. Detecting a joystick or a mouse "requires several calls and some movement" (autodoc); a CD32 pad is detected at once. `Open` does a few reads in a row without waiting and the pads that appear later are announced with `MLIT_PadArrival` in a later `Poll`.
- **Analog:** if `lowlevel.library`'s version is ≥ 40.27 and the read with `JP_ANALOGUE_PORT_MAGIC` gives `JP_TYPE_ANALOGUE`, the plugin also reads the axes and gives them as the **left stick** (`(value - 128) * 256`). The real centre is not guaranteed, so the first read is taken as the centre. Otherwise, digital only. No right stick or analog triggers this way: always 0.
- Digital translation **(UNVERIFIED: the physical layout of the CD32 pad and how the HID class distributes the buttons of a USB pad)**:

| Input | Output |
|---|---|
| red / blue / yellow / green | A / B / X / Y |
| forward / reverse | RB / LB |
| Play | Start |
| direction | d-pad (`MLIP_Up`...) |
| joystick: fire (red) / second button (blue) | A / B |

- `MLIA_PadCount` and `MLIA_PollMs` (8) according to 3.1. `Index` = port number (0 to 3), stable. No Back, Guide or stick clicks (they do not exist this way).
- The translation logic is in a pure header (`ll_map.h`), tested on the PC (`test_llmap`, 127 checks); what touches `lowlevel.library` can only be tested on the Amiga.
- `Poll` reads the four ports once each time the queue is drained; a removal is reported after 64 reads in a row without a pad (~0.5 s at 8 ms) because a joystick is detected with several reads; lowlevel's Y axis is inverted (UNVERIFIED). **It also reads port 0, where the system mouse may be** (the autodoc allows the read).

## 5. Default decisions

1. The direction goes **only to the d-pad** by default; option `input.padstick` (3.3).
2. CD32 pad colour map as in 4.2.
3. Polling every **8 ms** (no parameter).

## 6. What is not done and what is noted

- Sensors, touch panel, battery and LED from the program are not done. Rumble is in `GAMEPAD_GIP.md` (section 7); `lowlevel.mlplug` does not rumble.
- **Xbox One over USB:** no Neptune class serves it. The `arosx` class only attaches to interfaces of class 255, subclass 93, protocol 1 (Xbox 360/XInput; `classes/arosx/arosx.class.c`). The Xbox One speaks GIP (class 255, subclass 71, protocol 208) and is not HID, so neither `arosx` nor `hid` takes it, and nothing would appear through `lowlevel`. That is why `gip.mlplug` exists: see [GAMEPAD_GIP.md](GAMEPAD_GIP.md).
- **`arosx.library`** (Neptune; Xbox 360 pads wired or with a receiver) gives the complete pad: `struct AROSX_GAMEPAD` {`AROSX_GAMEPAD_*` buttons with the same values as the core's `*_FLAG`, triggers 0 to 255, 16-bit sticks} and connection/disconnection events (`AROSX_AddEventHandler`, with a message port). An `arosx.mlplug` would fit almost one to one into `MLInputPad`. **Not done.** It has to be seen whether it can be consumed without tasks or callbacks (it seems so: only the messages are read in `Poll`; UNVERIFIED).
- In `arosx.class.c` there is a **commented-out** sketch of a rumble packet (8 bytes on the output endpoint, copied from an input report): it is only a draft, not a tested packet.
- **Licences:** the Linux drivers `xone` and `xpad` are GPL-2.0. No code is copied from them; only format data is taken where the public documentation does not have it.
