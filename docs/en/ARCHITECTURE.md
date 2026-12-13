# Moonlight-Amiga architecture

Document version: 0.1.4 (16.11.2026). *[Versión en español](../ARQUITECTURA.md)*

How the work is split between pieces and why. The requirements are in [SPECIFICATION.md](SPECIFICATION.md); the exact functions of each piece, in [INTERFACES.md](INTERFACES.md).

In 0.1 none of this is implemented: it is the plan. What already exists are the headers in `include/moonlight/` and the tables in `sfd/`.

---

## 1. The pieces

```
+----------------------------------------------------------------------+
|                              Moonlight                               |   the program
|  arguments, PREFERENCES (read, check, save), session,                |
|  plugin choice, main loop                                            |
+------+-------------+-------------+-------------+-------------+------+
       |             |             |             |             |
       v             v             v             v             v
+------------+ +-----------+ +-----------+ +-----------+ +-----------+
| protocol   | | video     | | audio     | | input     | | interface |
| core       | | plugin    | | plugin    | | plugin(s) | | plugin    |
| (library)  | | *.mlplug  | | *.mlplug  | | *.mlplug  | | *.mlplug  |
+-----+------+ +-----+-----+ +-----+-----+ +-----+-----+ +-----+-----+
      |              |             |             |             |
      v              v             v             v             v
 bsdsocket      videocodec     opusfile      intuition       MUI
 AmiSSL         Picasso96      + AHI         lowlevel        (or ReAction,
                    |          or audio.device                 ClassAct...)
                    v          (Paula)
           videocore.codec (H.264)
           rpivid.codec    (H.265)
```

| Binary | Installed in | What it is | State |
|---|---|---|---|
| `Moonlight` | the program's drawer | the client: arguments, preferences, plugin choice, session | to do |
| protocol core | `PROGDIR:libs` | moonlight-common-c and the server part of Moonlight Embedded, as a library | to be decided (D-2) |
| `videocodec.mlplug` | `PROGDIR:Plugins` | video through `videocodec.library` | interface defined |
| `ahi.mlplug` | same | Opus with `opusfile.library`, output through AHI | interface defined |
| `paula.mlplug` | same | Opus with `opusfile.library`, output through the native audio (`audio.device`) | interface defined |
| `intuition.mlplug` | same | keyboard and mouse of the stream window | interface defined |
| `lowlevel.mlplug` | same | game pads through `lowlevel.library` | interface defined |
| `mui.mlplug` | same | the graphical interface in MUI: preferences editor and notices | interface defined |
| other interface plugins | same | the same interface in ReAction, ClassAct... | when they are wanted |

The programs look for their libraries first in `PROGDIR:libs` and then in the usual system paths, so that a version can be tested without installing it.

## 2. Why these borders

**The plugins are the layer that isolates the program from third-party libraries.** `videocodec.library` is itself already a layer over the hardware (its decoders are `.codec` files in `LIBS:videocodec/`). Even so the program does not call it directly: it calls a video plugin. If another decoding library shows up tomorrow, or software decoding is needed, another `.mlplug` plugin is written and the program does not change.

**Decoding and showing go in the same plugin.** The VideoCore writes the picture directly into the screen's memory. Separating "decoder" from "screen" would force the picture through the 68k, which is exactly what has to be avoided. That is why the screen is opened by the video plugin and lent to the program.

**The preferences belong to the program; the graphical interface is a plugin.** There is no separate preferences library: the program defines, reads, checks and saves them. When the user wants to edit them, the program loads an interface plugin and gives it two tables: the *description* of each preference (name, type, limits, options) and a working copy of the values. The plugin creates one control per preference, lets the user change the values and says which button it was closed with. It does not touch the disk.

From that come the "flavours": one plugin per graphical toolkit. Since the plugin is built by walking the table, adding a preference does not force touching any flavour, and writing a new flavour does not force touching the program.

**Input does not use callbacks.** Like `videocodec.library`: the plugin signals the program's task and the program collects the events. That way a plugin's code only runs inside the calls made to it and there is no need to think about which task runs what.

## 3. How the plugins are chosen

1. The program goes through `PROGDIR:Plugins` looking for `.mlplug` files. It is a single extension and a single drawer for all the classes.
2. It opens each one with `OpenLibrary()` and asks it for its card (`GetInfo`), which says which class it is.
3. It discards those that are not plugins or have another generation of the API (`ML_API_MAJOR`). The complete procedure, step by step, is in [PLUGIN_API.md](PLUGIN_API.md), section 3.
4. If the preferences name a plugin, it uses that one. If not, the highest-priority one that knows how to do what is asked (hardware ahead of software).

A plugin that does not find the library underneath it fails when opened and is simply discarded: this is how the program can start on a machine that lacks something and say what.

## 4. The video path

```
network -> protocol core -> Moonlight -> MLV_Submit() -> video plugin
                                                             |
                                          VC_SendPacket()    v
                                              videocodec.library -> VideoCore
                                                             |
                                    the picture appears in the screen's VRAM
                                                             |
                                       the plugin flips the page (ScrollVPort)
```

- The core hands over each frame as a list of chunks in Annex-B format. That is what `videocodec.library` asks for H.264 and H.265, so the plugin does not transform the data: it copies it into the session's packets.
- Moonlight Embedded does not pass timestamps to the decoder (`mmal.c`): each picture is shown as soon as it is ready. `videocodec.library` does not set the pace either. The plugin shows the most recent picture and drops those that arrive late.
- In full screen the plugin opens a screen four picture heights tall (three up to 0.1.54), imports its parts as output frames and moves the view to the one that has just been filled; the part that gets hidden is held for one refresh before it is released. It is the method of example 2 of `libraries/videocodec.h`.
- When the decoder loses the reference (lost packets, stream error), `MLV_Submit()` returns `MLERR_NEEDKEYFRAME` and the program asks the server for a key frame.

## 5. How H.265 comes in

There is no separate path. It is the same plugin and the same library:

1. `videocodec.mlplug` asks `videocodec.library` (`VC_QueryCodec()`) which decoder rows there are.
2. If there is one of `VCC_H265` (`rpivid.codec` puts it there when it is installed), the plugin announces `MLCODEC_H265` in its `MLV_QueryCodec()`.
3. The program crosses what the plugin announces with what the server admits and with the codec preference, and negotiates.
4. When opening, the plugin asks for the screen format; the library puts in place by itself the converter that H.265 needs.

While there is no decoder, step 2 does not happen and the program negotiates H.264. Nothing in the program has "H.264" written into it.

## 6. The audio path

```
network -> protocol core -> Moonlight -> MLA_Play() -> audio plugin
                                                           |
                               opus_multistream_decode()   v
                                                   opusfile.library
                                                           |
                                              16-bit PCM, 48 kHz
                                                           |
                               +---------------------------+----------------+
                               v                                            v
                  ahi.mlplug: as it is to AHI          paula.mlplug: lowers the frequency,
                                                       goes to 8 or 14 bits -> audio.device
```

The protocol delivers Opus packets without a container. `opusfile.library` exports libopus's decoder as it is (`opus_multistream_decoder_create()`, `opus_multistream_decode()`), which is what Moonlight Embedded's audio plugins use. Its output is already in the Amiga's byte order.

**Two outputs, two plugins.** The user chooses in the preferences (`module.audio`): `ahi` or `paula`.

- `ahi.mlplug` hands the sound to AHI without touching it. Where it comes out is decided by the AHI mode: HDMI with `videocore.audio`, a sound card, or Paula through AHI's own driver.
- `paula.mlplug` does not need AHI. It asks `audio.device` for the channels, as the system requires (no writing to Paula's registers), and adapts the sound to what Paula gives: lower frequency and 8 bits, or 14 bits by joining two channels per side.

The common part (decoding Opus) is a call to `opusfile.library` in each plugin, so there is no duplicated code to maintain. It remains to be checked whether that library's decoder accepts decoding directly at a lower frequency (24 kHz), which would save CPU and the step of lowering the frequency in the native plugin.

## 7. The input path

```
intuition (IDCMP of the stream window) -> intuition.mlplug --+
lowlevel.library (pads)                -> lowlevel.mlplug ---+-> MLI_Poll()
                                                              |
                                              Moonlight -> core -> network
```

The plugin translates the Amiga key code into the virtual code the protocol uses. The exit combination is recognised by the plugin and delivered as an `MLIT_Quit` event.

## 8. What comes from Moonlight Embedded

| Origin (`doc/moonlight-embedded-2.7.1`) | Destination | What changes |
|---|---|---|
| moonlight-common-c | protocol core | its platform layer (`Platform.c`, `PlatformThreads.h`, `PlatformSockets.c`, `PlatformCrypto.c`): threads through DOS processes and Exec semaphores, sockets through `bsdsocket.library`, encryption through AmiSSL. Also, what vbcc does not bring: see NOTAS.md, section 3 |
| `libgamestream/client.c` | protocol core | pairing uses OpenSSL: it moves to AmiSSL |
| `libgamestream/http.c` | protocol core | uses libcurl: replaced by an HTTP client of our own over `bsdsocket.library` and AmiSSL |
| `libgamestream/xml.c` | protocol core | uses expat: to be decided (D-4) |
| `libgamestream/mkcert.c` | protocol core | generates the client certificate with OpenSSL: moves to AmiSSL |
| `libgamestream/discover.c` | outside the 0.1 series | uses Avahi (mDNS) |
| `libgamestream/sps.c` and `third_party/h264bitstream` | `videocodec.mlplug`, if needed | touches up the SPS header for the Pi's decoder; it has to be checked whether `videocore.codec` needs it |
| `src/main.c`, `src/config.c` | `Moonlight` | `getopt` by `ReadArgs`; text file by IFF preferences |
| `src/connection.c` | `Moonlight` | almost the same |
| `src/video/*.c` | `videocodec.mlplug` | rewritten; `mmal.c` is the reference, it uses the same decoder |
| `src/audio/*.c` | `ahi.mlplug`, `paula.mlplug` | rewritten; `oss.c` is the simplest reference |
| `src/input/*.c` | `intuition.mlplug`, `lowlevel.mlplug` | rewritten; `evdev.c` and `sdl.c` are the reference |
| `src/loop.c`, `src/platform.c`, `src/sdl.c` | not used | replaced by Exec's signal loop and the plugin loading |

## 9. Tasks

With `Limelight.h` of moonlight-common-c already read, it comes out like this:

- **The core creates its own threads** to receive video, audio and control. On the Amiga they will be DOS processes created by its platform layer.
- **Video is collected, not received by callback.** The core has a mode designed for this (`CAPABILITY_PULL_RENDERER`): instead of calling the client from its thread with each frame, it leaves it in a queue and the client asks for it with `LiWaitForNextVideoFrame()` or `LiPollNextVideoFrame()` and returns it with `LiCompleteVideoFrame()`. That way **a single process of the program** takes the frame out of the queue and calls `MLV_Submit()`, which is just what the rules ask: `videocodec.library` wants a session to be always run by the same task, and opened by a Process.
- **Audio does arrive by callback** from the core's audio thread (`decodeAndPlaySample`). The callback copies the packet into a queue, and the program's `Moonlight audio` task opens, uses and closes the audio plugin (up to 0.4 the main task did it).
- **The main task** of `Moonlight` waits with `Wait()` for the signals of the input plugins, the end-of-connection notice and Ctrl-C, and sends the input with the `LiSend...()` functions.
- **The video plugin** also creates a process, one priority below, that flips the page, because `ScrollVPort()` blocks for 19 ms.
- **The interface plugin** runs in the main task, inside the call that opens it, and only outside a stream.

The core offers two more helps that fit this machine:

- `CAPABILITY_SLOW_OPUS_DECODER`: the client warns that it decodes Opus slowly and the server sends it lighter audio. It will be switched on or not according to what step E of the roadmap measures.
- `LiRequestIdrFrame()`: asking for a key frame, for when the video plugin returns `MLERR_NEEDKEYFRAME`.

### The network: `bsdsocket.library`, with nothing rewritten

All the network goes through `bsdsocket.library`. No stack and no network function of our own is written. The only thing done is to **connect** the code that already exists with the library:

- moonlight-common-c and ENet are already written with the BSD sockets interface (`socket`, `bind`, `connect`, `sendto`, `recvfrom`, `setsockopt`, `select`). On the Amiga those same calls are functions of `bsdsocket.library`, with the same names and arguments.
- Where the code uses something that the library calls differently, the equivalent function **of the library** is used: `CloseSocket()` for `close()`, `IoctlSocket()` for `ioctl()`, `WaitSelect()` for `select()` and for `poll()`, `Errno()` for `errno`.
- ENet separates its system part into one file per platform (`unix.c`, `win32.c`). The Amiga one is that same file with the calls pointed at `bsdsocket.library`.
- Each process that uses the network opens the library for itself, as it requires.

If some function the core needs is not in `bsdsocket.library` (to be seen: `getaddrinfo`, `inet_ntop`), it is solved with those that it does have (`gethostbyname`, `Inet_NtoA`), not by writing a new one.

## 10. Licences

This is not legal advice: it is what the licence files in `doc/` say.

| Piece | Licence | Note |
|---|---|---|
| Moonlight Embedded, moonlight-common-c | GPL-3.0 | what derives from them is GPL-3.0 |
| emu68-vchiq-library | BSD-3-Clause | its `AGENTS.md` forbids putting GPL code **in it**; using it from outside does not touch it |
| opusfile.library | 3-clause BSD | |
| MUI | proprietary, system library | only `mui.mlplug` uses it |

The plugins contain no Moonlight code, so their licence can be chosen separately (D-5).

## 11. Open decisions

| Id | Decision | Options | When it is needed |
|---|---|---|---|
| D-1 | Compiler | **decided on 16.11.2026: vbcc**, from MSYS2. It remains to be seen whether moonlight-common-c and the AmiSSL headers build with it; it is checked on reaching stage 0.2 | closed |
| D-2 | Shape of the protocol core | a shared library of its own; or code inside `Moonlight` | before porting moonlight-common-c |
| D-3 | C library | the compiler's, linked into each binary (exception to RD-01) | with D-1 |
| D-4 | XML of the server's answers | `expat.library`; or a minimal reader of our own | when porting `libgamestream` |
| D-5 | Licence of the own pieces without Moonlight code | GPL-3.0 like the rest; or another more open one | before publishing |
| D-6 | ARexx port in `Moonlight` so that any interface can drive it | yes or no | after the first stream |
