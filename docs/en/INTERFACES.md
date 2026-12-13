# Interfaces between the pieces

Document version: 0.1.5 (16.11.2026) — **Plugin API 1.0**. *[Versión en español](../INTERFACES.md)*

Here is every function a plugin offers to the program, class by class. What is common to all classes (how a plugin is loaded, the card, the function table, the five common functions, the stability rules) is in **[PLUGIN_API.md](PLUGIN_API.md)**, which is the governing document. The structures and tags are in `include/moonlight/`; the tables with their registers, in `sfd/`. If this document and a header contradict each other, the header rules and the document has to be corrected.

---

## 1. Common rules (summary)

The detail and the why, in PLUGIN_API.md. Here, what to keep in mind when reading the classes:

1. **Every plugin is a shared library** `PROGDIR:Plugins/<name>.mlplug`, opened with `OpenLibrary()`. All the classes share the extension.
2. **Positions 1 to 5 of the table are the same in all classes**: `GetInfo`, `OpenTagList`, `Close`, `GetAttr`, `SetAttrsTagList`. They are described only once, in section 6 of PLUGIN_API.md; in each class's sections it only says **what they mean for that class** (which tags `Open` accepts, which attributes `GetAttr` gives...). Positions 6 to 16 are reserved. Each class's functions start at 17.
3. **0 is correct; errors are negative** (`MLERR_*`). Functions that return a pointer return `NULL` on failure and leave the error in `MLPA_ErrorPtr` (which each class names with its prefix: `MLVA_ErrorPtr`...).
4. **Structures that cross the API start with `Size`.** The caller sets `Size` to its `sizeof`; the reader checks with `ML_HAS_FIELD()`.
5. **What is published does not change.** It is only added at the end (PLUGIN_API.md, section 4).
6. **No callbacks.** The plugin's code only runs inside the calls made to it. When it has something to deliver, it signals a task and that task collects it.
7. **Pointers passed to a function are only valid during the call**, unless the function says otherwise. What the plugin needs afterwards, it copies.
8. **One plugin of each class at a time per program**, except input ones, which may be several. The program keeps one library base per loaded class (`MLVideoBase`, `MLAudioBase`, `MLInputBase`, `MLGuiBase`).
9. **An unknown attribute or tag is not a usage error**: `GetAttr` answers `MLERR_UNSUPPORTED`; `Open` and `SetAttrs` ignore the tags they do not know.

---

## 2. Video plugin — `<name>.mlplug`

Header: `moonlight/video_plugin.h`. Table: `sfd/mlvideo.sfd`.

Table positions: 1 to 5, the common ones (`GetInfo`, `OpenTagList`, `Close`, `GetAttr`, `SetAttrsTagList`); 6 to 16 reserved; **17 `QueryCodec`, 18 `Submit`, 19 `GetStats`**.

### `LONG MLV_GetInfo(struct MLPlugInfo *info)`

Fills in the plugin's card: interface version, class (`MLMK_Video`), short name, description and priority.

- `info`: with `Size` already set.
- Returns: `ML_OK`, or `MLERR_BADPARAM` if `info` is `NULL` or `Size` does not even reach the `Kind` field.

It does not open hardware. It must be callable on a machine without the decoder installed.

### `LONG MLV_QueryCodec(ULONG index, struct MLVideoCodecCaps *caps)`

Enumerates what the plugin decodes **on this machine, now**. It is called with `index` 0, 1, 2... until it fails.

- Returns: `ML_OK` and the row filled in; `MLERR_BADPARAM` when there are no more rows; `MLERR_NODEVICE` if the library underneath is missing.

The plugin asks its library on every call, it does not keep a fixed list. That way the H.265 codec appears the day its decoder is installed.

### `struct MLVideo *MLV_OpenTagList(struct TagItem *tags)`

Opens the screen or window and the decoder for a stream.

- Mandatory tags: `MLVA_Codec`, `MLVA_Width`, `MLVA_Height`.
- Optional: `MLVA_Fps`, `MLVA_DisplayID`, `MLVA_Windowed`, `MLVA_PubScreen`, `MLVA_KeepAspect`, `MLVA_Depth` (since 1.6: 16 or 32 bits per pixel, 16 by default), `MLVA_LowLatency` (since 1.9: the stream carries no B-frames, the plugin reduces the decoder's queue; off by default; an older plugin ignores it), `MLVA_ErrorPtr`.
- Returns: the open stream, or `NULL`. Errors in `MLVA_ErrorPtr`: `MLERR_UNSUPPORTED` (codec or size outside what `MLV_QueryCodec()` gives), `MLERR_NODEVICE` (no valid screen mode, or the hardware is missing), `MLERR_NOMEM`.

If it fails it leaves nothing open.

### `VOID MLV_Close(struct MLVideo *video)`

Closes the decoder and then the screen, in that order. Accepts `NULL`. After this call the pointers that `MLV_GetAttr()` gave are no longer valid: the program closes its input plugins first.

> Behaviour of `videocodec.mlplug` (tested since 0.1.9): `MLV_Submit` with `Buffers == NULL` only serves the decoder (it drains what is pending); `MLV_Submit` with `FrameType == MLVFT_Flush` (API 1.1) announces the end of the stream: an empty packet with the end mark is sent to the decoder and the pictures that come out keep being served; `MLVA_Windowed` gives `MLERR_UNSUPPORTED`; open, send and close must be done from the same task.

### `LONG MLV_Submit(struct MLVideo *video, struct MLVideoUnit *unit)`

Delivers a compressed frame, or (`FrameType == MLVFT_Flush`, API 1.1) announces that no more will come so that the decoder outputs the last pictures it retains. It may be called from a task other than the one that opened the stream, but always the same one.

- Returns: `ML_OK`; `MLERR_NEEDKEYFRAME` if the plugin has lost the reference and the program must ask for a key frame; `MLERR_STREAM` if the stream cannot be decoded (unsupported profile or size); `MLERR_TRANSPORT` if the hardware has stopped answering, and then only `MLV_Close()` is left.

It does not block longer than it takes to copy the data. If the decoder has no room, the plugin discards and returns `MLERR_NEEDKEYFRAME`.

### `LONG MLV_GetAttr(struct MLVideo *video, ULONG attr, ULONG *storage)`  — position 4

Reads an attribute of the open stream: `MLVA_Window`, `MLVA_Screen` and, since 1.4, `MLVA_SigMask` (the mask of the plugin's signal, so that the program waits for it with `Wait()` together with its own; 0 if it uses none).

- Returns: `ML_OK`, or `MLERR_UNSUPPORTED` if the attribute does not exist.

### `LONG MLV_SetAttrsTagList(struct MLVideo *video, struct TagItem *tags)`  — position 5

In API 1.0 the video plugin has no attributes to change with the stream open: it returns `MLERR_UNSUPPORTED`. It exists so that the table is the same as in all the classes.

### `LONG MLV_Service(struct MLVideo *video, ULONG *nextMs)`  — position 20 (since API 1.4)

Serves the plugin without handing it data: it collects what the decoder has finished and shows it at once, without retaining anything. In `*nextMs` it returns how many milliseconds remain until the plugin has something to do (releasing a retained part; 0 = nothing pending: it is enough to wait for the `MLVA_SigMask` signal or the next delivery). The program calls it when that signal fires or that deadline expires. From the same task that opened the stream. It does not block.

- Returns: `ML_OK`, or the same serious errors as `MLV_Submit` (`MLERR_STREAM`, `MLERR_TRANSPORT`); `MLERR_BADSTATE` if the stream is not open.
- A plugin older than 1.4 does not have this position: the program checks `ApiMinor >= 4` before calling it.

### `LONG MLV_GetStats(struct MLVideo *video, struct MLVideoStats *stats)`

Copies the counters. Cheap: it can be called once a second.

Since API 1.7 the structure also carries decoding and presentation times (`DecodeCount`, `DecodeSumUs`, `DecodeMaxUs`, `PresentSumUs`, `PresentMaxUs`). It is copied up to the requested `Size`: the caller zeroes the structure beforehand and checks `ApiMinor >= 7`. Since API 1.8, in addition, `InflightSum` and `InflightMax` (frames inside the decoder as each picture comes out; check `ApiMinor >= 8`).

---

## 3. Audio plugin — `<name>.mlplug`

Header: `moonlight/audio_plugin.h`. Table: `sfd/mlaudio.sfd`.

Positions: 1 to 5 common; 6 to 16 reserved; **17 `GetCaps`, 18 `Play`, 19 `GetStats`**. (`GetAttr` defines no attributes in 1.0 and returns `MLERR_UNSUPPORTED`.)

### `LONG MLA_GetInfo(struct MLPlugInfo *info)`

Like `MLV_GetInfo()`, with class `MLMK_Audio`.

> Behaviour of `ahi.mlplug` and `paula.mlplug` (0.1.11, untested): both share decoding (`opusfile.library`, multichannel decoder) and only accept **mono or stereo** (`MaxChannels = 2`; a larger `MLAA_Channels` gives `MLERR_UNSUPPORTED`: AHI per device and Paula do not have 5.1). They gather the packets into blocks of about 20 ms and keep four queued; if none is free they **drop** the packet (`PacketsDropped`). A packet of length 0 is treated as a loss and the decoder conceals it. Open, send and close, from the same task.
>
> `ahi.mlplug`: uses AHI's **device interface** (`CMD_WRITE`, 16-bit stereo at 48000 Hz, requests chained with `ahir_Link`). `MLAA_AHIMode` is taken as the AHI **unit** (0 to 3; outside that range, 0); the concrete audio mode is decided by AHI through its preferences.
>
> `paula.mlplug`: resamples 48000 Hz to the frequency requested with `MLAA_OutputRate` (up to 28603 Hz on PAL; 0 = the highest) by linear interpolation, 8 bits per channel, or 14 bits with `MLAA_HighQuality` (four Paula channels: the loud one with the high 8 bits, the weak one, at volume 1, with the low 6). It starts the channels together with `CMD_STOP`/`CMD_START`. If another program has Paula's channels, `MLA_OpenTagList` gives `MLERR_NODEVICE`.

### `LONG MLA_GetCaps(struct MLAudioCaps *caps)`

Says how many channels the plugin admits on this machine, and the frequency and resolution of its output (48000 Hz and 16 bits through AHI; less through the native audio, which also sets `MLACF_Resamples`).

- Returns: `ML_OK`, or `MLERR_NODEVICE` if the decoder or the audio output is missing.

### `struct MLAudio *MLA_OpenTagList(struct TagItem *tags)`

Opens the decoder and the output for a stream.

- Mandatory tags: `MLAA_SampleRate`, `MLAA_Channels`, `MLAA_Streams`, `MLAA_CoupledStreams`, `MLAA_Mapping`, `MLAA_SamplesPerFrame`. They are the values the protocol gives when the stream starts.
- Optional: `MLAA_AHIMode` (AHI plugins only), `MLAA_OutputRate`, `MLAA_HighQuality` (native audio only), `MLAA_SwapChannels` (AHI plugins only, API 1.32), `MLAA_ErrorPtr`. A plugin ignores the tags that are not for it.
- Returns: the open stream, or `NULL`. `MLERR_NODEVICE` if the output is not available: there is no AHI, or Paula's channels are held by another program.

The stream is always described at 48000 Hz. If the output does not reach that frequency, lowering the frequency is the plugin's job.

### `VOID MLA_Close(struct MLAudio *audio)`

Stops playback, waits for the output to return its blocks and closes. Accepts `NULL`.

### `LONG MLA_Play(struct MLAudio *audio, UBYTE *data, LONG length)`

Decodes a packet and queues it for playback.

- `data`, `length`: an Opus packet as it arrives. `length` 0 means a lost packet: the decoder fills in the gap.
- Returns: `ML_OK`; `MLERR_STREAM` if the decoder rejects the packet (it is counted and things go on); `MLERR_NODEVICE` if the output has failed.

If the output queue is running late, the plugin discards the packet instead of accumulating latency.

### `LONG MLA_SetAttrsTagList(struct MLAudio *audio, struct TagItem *tags)`  — position 5

Changes the volume (`MLAA_Volume`) with the stream running.

### `LONG MLA_GetStats(struct MLAudio *audio, struct MLAudioStats *stats)`

Copies the counters, among them the average time to decode a packet. It is the measure that says whether the 68k keeps up in real time.

---

## 4. Input plugin — `<name>.mlplug`

Header: `moonlight/input_plugin.h`. Table: `sfd/mlinput.sfd`.

Positions: 1 to 5 common; 6 to 16 reserved; **17 `Poll`, 18 `Rumble`**. `GetAttr` and `SetAttrsTagList` define no attributes in 1.0 and return `MLERR_UNSUPPORTED`.

### `LONG MLI_GetInfo(struct MLPlugInfo *info)`

Like `MLV_GetInfo()`, with class `MLMK_Input`.

### `struct MLInput *MLI_OpenTagList(struct TagItem *tags)`

Starts collecting input.

- Mandatory tag: `MLIA_SigMask` (a single bit).
- Optional: `MLIA_Window` (mandatory for a keyboard and mouse plugin; **not** needed in a pad plugin, API 1.11), `MLIA_SigTask`, `MLIA_GrabMouse`, `MLIA_ErrorPtr`.
- Returns: the open source, or `NULL`.

### `VOID MLI_Close(struct MLInput *input)`

Stops collecting input and releases the mouse if it had captured it. Accepts `NULL`. It is called before `MLV_Close()`.

### `LONG MLI_Poll(struct MLInput *input, struct MLInputEvent *event)`

Collects one event.

- Returns: 1 if it has filled in `event`, 0 if none is left.

The program calls it in a loop until it returns 0 every time it receives the signal. Consecutive mouse movements already arrive added up into one.

`MLIA_SigMask` carries **a single bit**. `MLInputKey.Code` is the Windows virtual key code without the protocol's `0x80` prefix. How `intuition.mlplug` does it:.

### `LONG MLI_Rumble(struct MLInput *input, ULONG pad, ULONG lowFrequency, ULONG highFrequency)`

Makes a pad vibrate, if it can.

- Returns: `ML_OK`, or `MLERR_UNSUPPORTED`.

---

## 5. Graphical interface plugin — `<name>.mlplug`

Headers: `moonlight/gui_plugin.h` and `moonlight/prefs.h`. Table: `sfd/mlgui.sfd`. Positions: 1 to 5 common; 6 to 16 reserved; **17 `EditPrefsTagList`, 18 `MessageTagList`; since 1.5, 19 `MainRunTagList`, 20 `MainStatusTagList`, 21 `MainClose`**. List of preferences and file: [PREFERENCES.md](PREFERENCES.md).

Each plugin of this class is a flavour of the interface: `mui.mlplug` the first. The program loads it only when a window is needed.

### `LONG MLG_GetInfo(struct MLPlugInfo *info)`

Like `MLV_GetInfo()`, with class `MLMK_Gui`. It does not open the graphics library: it must be callable on a machine without MUI installed.

### `struct MLGui *MLG_OpenTagList(struct TagItem *tags)` and `VOID MLG_Close(struct MLGui *gui)`

`Open` is where the plugin opens its graphics library (`muimaster.library` in the MUI flavour) and it fails with `MLERR_NODEVICE` if it is not there. `Close` closes it. The two calls below receive the handler that `Open` returns. Tags of `Open`: `MLGA_PubScreen`, `MLGA_Title`, `MLGA_ErrorPtr` (common). `GetAttr` and `SetAttrsTagList` define no attributes in 1.0.

### `LONG MLG_EditPrefsTagList(struct MLGui *gui, struct MLPrefSet *set, struct TagItem *tags)`

Opens the preferences editor and **does not return until the user closes it**.

- `set`: the descriptions and the working copy of the values. The plugin changes `set->Values` and nothing else.
- Optional tags: `MLGA_PubScreen`, `MLGA_Title`, `MLGA_BadPref`.
- Returns: `MLGR_Save`, `MLGR_Use` or `MLGR_Cancel`; or a negative `MLERR_*` if it could not open the window (`MLERR_NODEVICE` if the graphics library is missing).

What the plugin guarantees:

- One control per preference, according to its type: number, check box, list of options, text. Spread over pages according to `Group`.
- The values it leaves are within `Min` and `Max`, are one of the `Choices`, or fit in `MaxLength`.
- Preferences with `Suggestions` offer that list and also let another value be typed.
- A preference it does not know is still shown, with its `Name`, if it has no translated text for it.
- With `MLGR_Cancel` the values may have been left changed: the program discards the copy.

A flavour may give a better control to the preferences it knows (a screen mode selector for `video.displayid`, an AHI mode one for `audio.ahiunit`). It is an improvement of the flavour, not an obligation.

What the program does around the call:

1. It prepares the working copy from the preferences in use and opens the plugin (`MLG_OpenTagList()`).
2. It calls `MLG_EditPrefsTagList()`.
3. With `MLGR_Use` or `MLGR_Save`, it checks the rules that cross several preferences (for example, width a multiple of 32). If any fails, it shows the reason with `MLG_MessageTagList()` and goes back to step 2 with `MLGA_BadPref`.
4. It writes the file: `ENV:` with Use, `ENV:` and `ENVARC:` with Save.

### `LONG MLG_MessageTagList(struct MLGui *gui, CONST_STRPTR text, struct TagItem *tags)`

Shows a notice with an OK button and waits for the user to close it.

- Optional tags: `MLGA_Title`, `MLGA_PubScreen`, `MLGA_MessageKind`.
- Returns: `ML_OK`, or an `MLERR_*` if it could not open it.

### `LONG MLG_MainRunTagList(struct MLGui *gui, struct MLGuiMain *main, struct TagItem *tags)` — position 19 (since API 1.5)

The main window. It opens the window, or rebuilds it with the data of `main` if it was already open, and **does not return until the user presses an action button**. The window stays open on return.

- `main`: list of servers (`Servers`, `ServerCount`, `ServerSel`), of applications (`Apps`, `AppCount`, `AppSel`) and the state of the keys (`Paired`). Input and output: the plugin leaves what the user chose or typed. `Size` must be at least `sizeof(struct MLGuiMain)`.
- Optional tags: `MLGA_PubScreen`, `MLGA_Title`, `MLGA_Status` (initial text of the status line), `MLGA_StartAction` (1.15: action that the plugin returns as soon as the window is open; the program uses it to look for servers with the window in view).
- Returns: `MLGX_Exit`, `MLGX_Connect`, `MLGX_Pair`, `MLGX_Refresh`, `MLGX_CloseApp`, `MLGX_Prefs`, `MLGX_Find` or `MLGX_Select` (these two since API 1.15), `MLGX_AppSel` or `MLGX_Art` (since 1.16: another application chosen; refresh covers); or a negative `MLERR_*` (`MLERR_NODEVICE` if the window could not be opened).
- The plugin resolves New, Remove and renaming a server on its own (they change `main->Servers`). It touches neither disk nor network.

### `LONG MLG_MainStatusTagList(struct MLGui *gui, CONST_STRPTR text, struct TagItem *tags)` — position 20 (since 1.5)

Sets the status line text (`text` NULL = does not change it) and lets MUI serve what is pending **once**, without waiting. Tag `MLGA_Busy` (`TRUE` disables the controls while the program works, `FALSE` enables them). Returns `ML_OK`, or `MLERR_BADPARAM` if there is no window.

Since 1.33, `MLGA_ScreenName` (`UBYTE *`, a buffer of `MLG_SCREENNAME` = 140 bytes): the plugin writes into it the name of the public screen the main window is on now, or an empty string if it is not open or its screen is not public. The program asks for it each time it is about to open another window (preferences editor, windowed video) so that it appears on the same screen; an earlier plugin ignores it and the program clears the buffer before the call.

Since 1.34, in session mode `MLG_MainStatusTagList` may return `MLGX_ScreenChanged` (once): the main window was (re)opened and may be on another screen (MUI closes and reopens its windows when iconifying and when the preferences change). It does not say that it changed: the program asks `MLGA_ScreenName` again and moves the video window only if the screen is different.

### `VOID MLG_MainClose(struct MLGui *gui)` — position 21 (since 1.5)

Closes and releases the main window. `MLG_Close()` also releases it if it was forgotten.

A program of API older than 1.5 does not call these three; a flavour older than 1.5 does not have them: the program checks `ApiMinor >= 5` and that `lib_NegSize` reaches position 21 before offering the window (`src/gui_main.c`).

### Without a graphical interface

If there is no `.mlplug` plugin that can be opened, the program keeps working from the Shell: the preferences can be given on the command line and the notices come out on the console.

---

## 6. The program seen from outside

How the program is operated. Three ways, from the simplest to the most complete; only the first is planned for the 0.1 series:

1. **Command line.** `Moonlight` with a `ReadArgs` template. Draft:

   ```
   HOST,ACTION/K,APP/K,PIN/K,WIDTH/N,HEIGHT/N,FPS/N,BITRATE/N,CODEC/K,AUDIO/K,GUI/K,WINDOW/S,VERBOSE/S,SET/M,USE/S,SAVE/S
   ```

   (0.1.6 added `SET/M` — any preference by its name, e.g. `SET video.fps=60` —, `USE/S` and `SAVE/S`, which write `ENV:` and `ENVARC:`.)

   `ACTION` is `STREAM` (the default once it exists; in 0.1.6 it is `SHOW`, which lists the preferences), `PAIR`, `UNPAIR`, `LIST`, `QUIT` or `PREFS`, which opens the preferences editor with the chosen flavour. `AUDIO` and `GUI` choose a plugin for that time (`AUDIO=paula`, `GUI=mui`). What is not given on the line is taken from the preferences. The return code follows the AmigaOS custom (0, 5, 10, 20).
2. **Tool types** of the icon, with the same names.
3. **ARexx port** (decision D-6), to drive it from scripts.
