# Moonlight-Amiga specification

Document version: 0.1.1 (16.11.2026). *[Versión en español](../ESPECIFICACION.md)*

This document says **what** the program has to do and with which limits. The **how** is in [ARCHITECTURE.md](ARCHITECTURE.md) and the contracts between pieces in [INTERFACES.md](INTERFACES.md).

---

## 1. Purpose

A Moonlight client for AmigaOS 3.x: the Amiga connects to a PC that runs Sunshine (or NVIDIA GameStream), receives its picture and sound live and sends back keyboard, mouse and game pads.

It starts from Moonlight Embedded 2.7.1 and its protocol core, moonlight-common-c. Video decoding is done by the Raspberry Pi's VideoCore through `videocodec.library`; the 68k takes care of the network, the protocol, the audio and the input.

## 2. Target machine

| Item | Requirement | Where it comes from |
|---|---|---|
| Accelerator | PiStorm32 with a PI4/CM4 (BCM2711) | the project's target |
| Emulation | Emu68 later than 1.1.0-beta.1, with `dtoverlay=cma` in `config.txt` | emu68-vchiq-library README |
| System | AmigaOS 3.x; tested on 3.2 | |
| Graphics | Picasso96 with an RTG screen | emu68-vchiq-library README |
| Video | `videocodec.library` with `videocore.codec` (H.264); `rpivid.codec` for H.265 | same |
| Audio | `opusfile.library` 1.0 for the installed CPU; for the output, AHI 4 or 6 **or** the Amiga's native audio (`audio.device`) | opusfile.readme |
| Network | TCP/IP stack with `bsdsocket.library` (Roadshow or another) | |
| Encryption | AmiSSL | needed for pairing and for HTTPS |

The reference machine runs at 2.2 GHz. No performance figure in this document has been measured on it yet: they are those of each library's documentation.

## 3. Functional requirements

Each requirement has an identifier so that it can be cited in the changelog and in the tests.

| Id | Requirement |
|---|---|
| RF-01 | Pair the Amiga with a server by PIN, and undo the pairing. |
| RF-02 | List the applications a paired server offers. |
| RF-03 | Start the stream of an application and show it full screen on an RTG screen. |
| RF-04 | Show it also in a window of a public screen (slower: it carries one copy per frame). |
| RF-05 | Play the stream's sound in stereo, through AHI or the Amiga's native audio (Paula), as the user chooses. |
| RF-06 | Send keyboard and mouse to the server. |
| RF-07 | Send game pads to the server. |
| RF-08 | Leave the stream with a key combination and leave the Amiga as it was. |
| RF-09 | Close the running application on the server, on request. |
| RF-10 | Save and read preferences; each with a reasonable default value. |
| RF-11 | Work from the Shell (`ReadArgs` template) and from Workbench (tooltypes). |
| RF-12 | Offer a graphical interface to edit the preferences. The first flavour is MUI. |
| RF-13 | Report on exit what happened: frames shown and dropped, audio errors. |
| RF-14 | Say clearly what is missing when it cannot start (library, screen mode, memory of video). |

Out of the scope of the 0.1 series: automatic server discovery (mDNS), 5.1 and 7.1 sound, HDR, AV1, microphone, touch, and Moonlight Embedded's pad mapping by file.

## 4. Design requirements

These are the rules the user has set for the project. They override any implementation shortcut.

| Id | Requirement |
|---|---|
| RD-01 | **Shared libraries, nothing statically linked.** Everything that is a functional library (audio codec, video decoder, encryption, graphical interface, the project's own pieces) is opened with `OpenLibrary()`. The only exception: the startup code and the compiler's C library, which on 68k AmigaOS go inside every binary. |
| RD-02 | **Modular design.** Video, audio and input are plugins loaded at run time. Changing the decoder or the audio output is installing another plugin, without recompiling the program. |
| RD-03 | **The graphical interface is not part of the program: it is a plugin with flavours.** The program defines, reads and saves the preferences itself (there is no separate preferences library) and loads an interface plugin (`mui.mlplug` the first) so that the user can edit them. Another flavour (ReAction, ClassAct...) is another plugin, without touching the program. |
| RD-04 | **H.265 by choice.** The program has no codec written in: it asks for the one `video.codec` picks if the server offers it and the video plugin announces it (`QueryCodec`) at that size; otherwise it uses H.264. `auto` picks H.265 when it can (0.4); with `h265` forced, if it cannot, the warning also shows over the video. |
| RD-05 | **Amiga philosophy.** System functions are used for what the system already does: `ReadArgs`, tooltypes, `ENV:`/`ENVARC:`, IFF for the preferences, AHI, Picasso96, signals and message ports. No going around the system. |
| RD-06 | **Code a person can read.** Clear names, short functions, a comment at the start of each file saying what it does, and a comment per function. |
| RD-07 | **Everything documented.** Each piece has its specification before it is written; each decision is noted with its reason. |
| RD-08 | **Small versions.** Each change is a new version (0.1, 0.1.1, 0.1.2...) with its changelog entry. See [VERSIONING.md](VERSIONING.md). |
| RD-09 | **The indications of the `.md` files in each third-party folder are followed** when its content is used or touched. |
| RD-10 | **The plugin API is stable and independent of the program's version.** One extension (`.mlplug`), one drawer (`PROGDIR:Plugins`), the same common table in the four classes; what is published never changes, it is only added to. The user asked for it: the API has to be coherent and not change with each version; see [PLUGIN_API.md](PLUGIN_API.md). |

## 5. Known limits

They come from the documentation of the libraries in `doc/`. The program must respect them when negotiating with the server, because the VideoCore firmware gives no warning when they are exceeded: it gives bad pictures or none.

### 5.1 H.264 video (`videocore.codec`)

| Limit | Value | Consequence for Moonlight |
|---|---|---|
| Format | Annex-B, 8 bits, 4:2:0, Baseline, Main or High profile | never ask for HDR or 4:4:4 with H.264 |
| Size | 2032 pixels wide and 8192 macroblocks at most | cap at 1920x1080 |
| Rate | 1080p at 60 fps with 64 Mbit/s is decoded at 67 fps | decoding is not the bottleneck |
| Rows | whole groups of 32 pixels, even height | 1920, 1280, 1024, 800 and 640 are valid; 1366 is not |
| Screen formats | RGB16 (R5G6B5PC), RGB24, BGR24, BGRA32, RGBA32; never ARGB | the screen is opened in one of these |
| RTG memory | 1080p full screen asks for 32 MiB (`dtoverlay=videocore,mem=32`) | with less, about 17 fps |
| VPU memory | a 1080p fits in the default `gpu_mem`; more than 10 reference frames ask for `gpu_mem=128` | warn if opening gives a device out-of-memory |
| Screen change | `ScrollVPort()` costs 19 ms per change | the page flip goes in an auxiliary process |
| Window | a 68k copy of up to 8 MB per frame at 1080p | the window is the slow mode |

### 5.2 H.265 video

`videocodec.library` 0.5 already defines `VCC_H265` and puts a converter behind the decoder by itself to give the screen's format. The decoder is `rpivid.codec`, which uses the PI4/CM4's HEVC block and **is not in the `doc/` folder**: it comes in emu68-driver-stack. Its limits are in its own README, which has to be read before H.265 is switched on. The 10-bit format is defined in the header but the VideoCore converter rejects it, so HDR stays out.

### 5.3 Audio

| Limit | Value |
|---|---|
| Output of `opusfile.library` | always 48 kHz, 16 bits signed, big endian |
| CPU | one library per CPU; the 68040 one must not be used on a 68060 |
| Speed measured by its author (68080, 68040 build) | stereo CELT 128 kbit/s: 1.60 times real time; 5.1 at 256 kbit/s: 0.53 times |
| Speed on Emu68 | not measured |
| Latency of `videocore.audio` (AHI output through HDMI) | about 40 ms |

Native audio also has Paula's limits, which belong to the Amiga's hardware and are **still to be checked on the machine**: four 8-bit channels (two per side), a top frequency around 28 kHz with the normal screen modes, and 14 bits if two channels per side are joined. The stream's 48 kHz 16-bit sound has to be reduced in frequency and in resolution. It comes out of the Amiga's audio connectors, not through HDMI.

### 5.4 Reliability

If the VideoCore stops answering it only recovers with Ctrl-Amiga-Amiga, which restarts the Pi. The program must detect the link error, close its own things in an orderly way and say so; it cannot fix it.

## 6. Performance goals

They are goals, not promises. They are replaced by measurements as soon as there are any.

| Goal | Value | State |
|---|---|---|
| First | 1280x720 at 30 fps with stereo sound and input | not measured |
| Second | 1280x720 at 60 fps | not measured |
| Third | 1920x1080 at 30 fps | not measured |
| Aspiration | 1920x1080 at 60 fps | not measured |

The default value of the preferences is the first goal.

## 7. Acceptance criteria

A version that adds a piece is not taken as good until:

1. it builds without warnings with the chosen compiler;
2. its test program runs on the reference machine and the user confirms it;
3. what was measured is noted with the date;
4. the documentation of that piece says what the piece really does.
