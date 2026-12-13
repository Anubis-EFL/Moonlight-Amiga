# Preferences

Document version: 0.1.23 (17.11.2026). *[Versión en español](../PREFERENCIAS.md)*

Which preferences there are, where they are kept and in which format. The exact identifiers are in `include/moonlight/prefs.h`.

---

## 1. Where they are kept

Like any AmigaOS preference:

| File | What for |
|---|---|
| `ENV:Moonlight/Moonlight.prefs` | the ones in use (Use button) |
| `ENVARC:Moonlight/Moonlight.prefs` | the ones that survive a reboot (Save button) |
| `ENVARC:Moonlight/keys/` | the pairing keys, unless the preference says another place |

The program reads `ENV:`. If there is no file, it starts with the default values; that is not an error.

## 2. File format

An IFF preferences file, which the program reads and writes with `iffparse.library`:

```
FORM PREF
  PRHD            standard preferences header (struct PrefHeader)
  MLPR            Moonlight's preferences
```

The `MLPR` chunk is a sequence of records, all of this shape, in Amiga byte order:

| Field | Size | Content |
|---|---|---|
| identifier | 4 bytes | `MLPID_*` |
| type | 2 bytes | `MLPT_*` |
| length | 2 bytes | bytes of the value that follows |
| value | *length* bytes | a `LONG` for number, boolean and option; the text without a final zero for text |
| padding | 0 or 1 byte | so that the next record starts at an even address |

Rules:

- A reader **ignores the identifiers it does not know** and carries on with the next record. That way a file written by a new version can be read by an old one.
- A preference that does not appear in the file has its default value.
- A published identifier never changes meaning or type.

## 3. List of preferences

| Name | Identifier | Type | Default | Limits or options |
|---|---|---|---|---|
| `host.address` | `MLPID_HostAddress` | text | empty | up to 255 characters |
| `host.port` | `MLPID_HostPort` | number | 47989 | 1 to 65535 |
| `host.app` | `MLPID_App` | text | `Desktop` | up to 127 characters |
| `video.width` | `MLPID_VideoWidth` | number | **1920** (up to 0.1.164, 1280) | 640 to 1920, multiple of 32 |
| `video.height` | `MLPID_VideoHeight` | number | **1080** (up to 0.1.164, 720) | 360 to 1080, even |
| `video.fps` | `MLPID_VideoFps` | number | **60** (up to 0.1.164, 30) | 10 to 120 |
| `video.bitrate` | `MLPID_VideoBitrate` | number | 0 | 0 (automatic) or 500 to 150000 kbit/s |
| `video.codec` | `MLPID_VideoCodec` | option | `auto` | `auto`, `h264`, `h265`. `auto` picks H.265 if the server (`serverinfo`, with `MaxLumaPixelsHEVC` above 0) and the video plugin offer it, otherwise H.264, without a warning (0.4; always H.264 up to 0.3.43); `h264` always asks for H.264; `h265` asks for H.265 and, if it cannot, uses H.264 with a warning on the console, in the log and for a few seconds over the video |
| `video.displayid` | `MLPID_VideoDisplayID` | number | -1 | -1 (the best fit) or a ModeID |
| `video.windowed` | `MLPID_VideoWindowed` | boolean | no | |
| `video.keepaspect` | `MLPID_VideoKeepAspect` | boolean | yes | |
| `video.depth` | `MLPID_VideoDepth` | option | **`32`** (up to 0.1.164, `16`) | `16`, `32`: bits per pixel of the screen (0.1.73; with 32 a video plugin API 1.6 is needed). Number 18 |
| `video.pacing` | `MLPID_VideoPacing` | boolean | **yes** | presentation queue of one picture per refresh: it spreads the pictures at an even rhythm at the cost of up to one refresh of waiting. **On by default since 0.1.95**; switched off with `video.pacing = no`. It needs a video plugin 1.10 and 4 screen parts. Number 70 |
| `video.lowlatency` | `MLPID_VideoLowLatency` | boolean | **yes** | decoder low latency: the stream carries no B-frames and the plugin does not let the decoder hold back frames. Set to no only if the server uses B-frames or to compare. With a video plugin older than API 1.9 it has no effect. Number 19 |
| `misc.quickprefs` | `MLPID_QuickPrefs` | boolean | **yes** | shows the quick preferences area of the main window; **Misc** page. Number 71 |
| `audio.channels` | `MLPID_AudioChannels` | option | `2` | `2`, `6`, `8` |
| `audio.ahiswap` | `MLPID_AudioAHISwap` | boolean | no | (0.5) AHI only: swaps the left and right channel before writing to AHI. For setups where AHI sounds the wrong way round. It does not apply to the `paula` plugin. If AHI's `AHIpaulaSwapChannels` variable is also set, the channels are swapped twice and sound reversed again: use only one of the two |
| `audio.ahiunit` | `MLPID_AudioAHIMode` | option | `0` | AHI only: the AHI **unit** (`0` to `3`, the one in the AHI preferences). Up to 0.1.109 it was called `audio.ahimode` (a misleading name: the plugin always used it as the unit) and accepted up to 2147483647; `audio.ahimode` is still understood on the command line |
| `audio.playonhost` | `MLPID_AudioPlayOnHost` | boolean | no | |
| `audio.volume` | `MLPID_AudioVolume` | number | 100 | 0 to 100 |
| `audio.outputrate` | `MLPID_AudioOutputRate` | number | 0 | 0 (the best of the output) or 8000 to 48000 Hz |
| `audio.highquality` | `MLPID_AudioHighQuality` | boolean | no | native audio only: 14 bits instead of 8 |
| `input.viewonly` | `MLPID_InputViewOnly` | boolean | no | |
| `input.grabmouse` | `MLPID_InputGrabMouse` | boolean | yes | |
| `input.paddead` | `MLPID_InputPadDead` | number | 8 | 0 to 50: % of the sticks' travel that is ignored (radial dead zone with rescaling, 0 = none) |
| `input.padstick` | `MLPID_InputPadStick` | option | `dpad` | `dpad`, `left`, `both`: where the direction of a pad without an analogue stick goes |
| `net.packetsize` | `MLPID_NetPacketSize` | number | 1392 | 512 to 1472 |
| `net.remote` | `MLPID_NetRemote` | option | `auto` | `auto`, `no`, `yes` |
| `net.discover` | `MLPID_NetDiscover` | yes/no | yes | (0.1.121) when the main window opens it looks for servers by mDNS, checks the state of those in the list and, if the chosen one is paired, asks for its applications. The **Find** button always works. |
| `module.video` | `MLPID_ModuleVideo` | plugin (4b) | `auto` | `auto` or the name of a video plugin; **Video** page |
| `module.audio` | `MLPID_ModuleAudio` | plugin (4b) | **`paula`** (up to 0.1.164, `auto`) | `auto`, `off` (no sound) or `ahi`, `paula`...; **Audio** page |
| `module.input` | `MLPID_ModuleInput` | plugin (4b) | `auto` | `auto`, `off` (only watch and listen) or a keyboard and mouse plugin; **Input** page |
| `module.pad` | `MLPID_ModulePad` | plugin (4b) | `auto` (0.1.115) | `auto` (all the pad ones), `off` (no pads) or `gip`, `lowlevel`...; **Input** page |
| `module.gui` | `MLPID_ModuleGui` | plugin (4b) | `auto` | `auto` or an interface flavour; **Interface** page |
| `misc.keydir` | `MLPID_KeyDir` | text | `ENVARC:Moonlight/keys` | up to 255 characters |
| `misc.quitappafter` | `MLPID_QuitAppAfter` | boolean | no | |
| `misc.optimizegame` | `MLPID_OptimizeGame` | boolean | yes | |
| `misc.verbose` | `MLPID_Verbose` | number | 0 | 0 to 2 |
| `misc.showstats` | `MLPID_ShowStats` | boolean | no | |
| `misc.overlay` | `MLPID_StatsOverlay` | boolean | no | (0.1.227) statistics overlay over the video at the start; during the session it is changed with Ctrl+Alt+Shift+S. |
| `stream.pri.audio` | `MLPID_PriAudio` | number | **4** (up to 0.1.293, 3) | (0.1.296) -5 to 10. exec priority of the session's audio tasks. |
| `stream.pri.video` | `MLPID_PriVideo` | number | **3** (up to 0.1.293, 2) | (0.1.296) -5 to 10. Priority of the video and network tasks (the ones that receive and send the frames to the decoder) and, since 0.5, of the `Moonlight video` task |
| `stream.connwarn` | `MLPID_ConnWarn` | boolean | **yes** (1) | (0.3.1) "bad connection" warning during the stream: a red line over the video and, with the video in a window, a warning window. Same scope as moonlight-qt's connection warnings option: it only switches off the reversible warning; the cut-off warning (code ≠ 0 or startup failure) cannot be switched off. The threshold is decided by the core (30 % in 3 s, 15 % twice in a row; it goes back to good with ≤ 5 %). |
| `stream.pri.main` | `MLPID_PriMain` | number | **3** (up to 0.1.293, 2) | (0.1.296; in 0.1.291 it was called `stream.pri.gui`, default 0) -5 to 10. Priority of the main task while there is a session: it serves the window, the input and the game pads (since 0.5 the `Moonlight video` task hands the frames to `videocodec` and carries the heartbeats; with `ML_VIDEOTASK 0`, the main task does it as before). When it ends it goes back to the one it had |
| `misc.artdir` | `MLPID_ArtDir` | text | `ENVARC:Moonlight/Art` | (0.1.122) drawer of the applications' thumbnails, one subdrawer per server. Up to 255 characters |

Where the default values come from:

- **1280x720 at 30 fps** is the first performance goal of the specification. Moonlight Embedded uses 60 fps; here we start low until it is measured.
- **Port 47989 and packet of 1392** are Moonlight Embedded's (`src/config.c`).
- **The width and height limits** are those of `videocore.codec`. If a video plugin admits more, this table has to be reviewed: the real limits are given by the plugin, and the preferences library only prevents what no known plugin accepts.

The limits in the table are enforced when each value is changed (`MLP_SetNumber()`), and that is why an out-of-limits value never gets saved. There are also **rules that cross several preferences**, checked with `MLP_Check()` before using or saving:

| Rule | What for |
|---|---|
| `video.width` a multiple of 32 | the decoder requires it |
| `video.height` even | same |
| `video.bitrate` is 0 or at least 500 | below that there is no useful video |
| `audio.outputrate` is 0 or at least 8000 | below that Paula/AHI do not accept it |

State: table and rules **implemented in 0.1.6** (`src/prefs_table.c` and `src/prefs.c`) and tested on the PC. What would change if a video plugin admitted more (for example more than 1920x1080) is reviewed in this table.

## 3b. How the values are read

The order of priority, from lowest to highest: **default value → `ENV:` file → command line** and icon tooltypes (0.1.256). A value in the file that this version does not know, that has another type or that is out of limits **is ignored and counted**; the program warns about it and returns 5, but starts. A file cut off halfway applies what came before the cut and also warns.

## 4. Who does what

The preferences belong to the program. There is no preferences library.

| Task | Who |
|---|---|
| Define the preferences table (this document, `prefs.h`) | the program |
| Read and write the IFF file | the program |
| Check limits and cross rules | the program |
| Apply what comes on the command line or in the tooltypes above the file | the program |
| Draw the controls and collect what the user changes | the interface plugin (`.mlplug`) |
| Put the visible texts, translated, using `Name` as the key | the interface plugin, with its catalog |

The program gives the plugin a `struct MLPrefSet`: the table of descriptions and a working copy of the values. The plugin returns which button the window was closed with. The detail is in [INTERFACES.md](INTERFACES.md), section 5.

For the `module.*` preferences the program fills `Suggestions` with the plugins it has found on disk, so that the editor offers, for example, `ahi` and `paula` for audio and `mui` for the interface.

## 4b. Choosing a plugin (0.1.110, API 1.14)

**Problem:** up to 0.1.109 the five `module.*` were empty text boxes, and "empty" meant "automatic" without saying so; you could not see which plugins there are or which one is used, and a new plugin did not appear anywhere.

**Values (the same in the file, on the command line and in the interface):**

| Value | Means | Where it applies |
|---|---|---|
| `auto` | the highest-priority one of **its class** that can be opened; in a tie, the one whose name is lower in alphabetical order (the disk order no longer decides) | all |
| `off` (alias `none`) | use none: no sound, no keyboard or mouse, no pads | `module.audio`, `module.input`, `module.pad` |
| a name | exactly that plugin; if it is not there, the program says so and does not choose another | all |

The names `auto`, `off` and `none` are **reserved**: no plugin can be called that. By default all are `auto` (0.1.115: also `module.pad`; for pads `auto` opens **all** the plugins). **An empty value no longer exists:** a file saved with an earlier version that carries an empty text is read as that preference's default value (`auto`, also in `module.pad` since 0.1.115; up to 0.1.114 it was `off`).

**The program discovers the plugins.** Before opening the editor it goes through `PROGDIR:Plugins`, reads each one's card (`MLPlugInfo`: name, class, priority) and fills `Suggestions` of each `module.*` preference with those of **its class** (video, audio, input, pads, interface). A new plugin shows up by itself, without touching the table. `PLG_List(class, names, max)` in `src/plugin.c`; the lists live in the working copy (`MLP_SetPluginNames` in `prefs.c`), not in the constant table.

**Changes in `MLPrefDesc` (at the end of the structure; `Size` and `DescSize` already cover the growth):**
- `ULONG Flags`: `MLPF_PluginList` (1): the value is chosen from a closed list, not typed; `MLPF_AllowOff` (2): the list includes "None" (`off`).
- `ULONG PluginKind`: the `MLMK_*` of the class that is listed.
An interface plugin that does not know these fields (or an old program that does not carry them: shorter `d->Size`) treats the preference as normal text.

**How it looks in the `mui` interface (a cycle gadget per class, not a text box):**
- `Automatic (the one with highest priority)` and, if `MLPF_AllowOff`, `None`; then each plugin found, by its name.
- If the saved value is no longer installed, it still comes out as the last option with `(not found)` and is kept if the user does not change it.
- Each selector goes on the page of its subject, not on a separate "Plugins" page: `module.video` in **Video**, `module.audio` in **Audio**, `module.input` and `module.pad` in **Input**. The "Plugins" page is renamed **Interface** and only carries `module.gui`.

**Command line:** `SET module.input=auto`, `PAD=off`, `AUDIO=paula`... with no change of syntax; `auto`, `off` and `none` are accepted in any (in those that do not admit `off`, it is rejected with the usual invalid value message). The command line and the file still accept the name of a plugin that is not installed (useful on another machine); only the interface limits it to what was found.

## 5. Sound: AHI or native

`module.audio` decides where the sound comes out:

| Value | Plugin | Output |
|---|---|---|
| `ahi` | `ahi.mlplug` | AHI, on the unit of `audio.ahiunit` (0 to 3; the units are defined in the AHI preferences) |
| `paula` | `paula.mlplug` | the Amiga's native audio, through `audio.device` |
| `auto` | the highest-priority one that can be opened | AHI if it is installed; otherwise the native one |
| `off` | none | no sound (only the packets are counted) |

In the interface, the **Audio** page first carries this selector (Automatic / None / `ahi` / `paula`) and then `audio.ahiunit`, which only counts with `ahi` (with `paula` it does nothing). Choosing AHI's specific *audio mode* cannot be done with the device interface that `ahi.mlplug` uses (`INTERFACES.md`, `MLAA_AHIMode`); if it were wanted, `ahi.library` would be needed, and that stays as a separate idea.

`audio.outputrate` and `audio.highquality` fine-tune the output. With AHI the normal thing is to leave them as they are. With native audio, `audio.highquality` chooses between 8 bits and 14 bits, and `audio.outputrate` the frequency; with 0 the plugin chooses the highest one Paula can give with the screen mode in use.
