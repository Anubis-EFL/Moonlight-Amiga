# Moonlight-Amiga

[![es](https://img.shields.io/badge/lang-es-yellow.svg)](README.md) [![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](COPYING)

Moonlight client for the Amiga, compatible with Sunshine: it lets you use the desktop and play the games of a PC remotely from the Amiga, with low-latency picture and sound.

**Warning:** it needs an Amiga with a PiStorm32 and a PI4/CM4 running Emu68 1.1 beta.

I have tested it on an A1200 with a PiStorm32 and a CM4 running Emu68 1.1 beta, over a cable, against a PC with Sunshine. It should also work with GeForce Experience, but I have not tried it.

## What it does

- Pairs with the server and shows its applications.
- Starts the session full screen or in a Workbench window.
- Sound through Paula or AHI.
- H.264 and H.265 video: with `video.codec=auto` (the default) H.265 is chosen if the server and `rpivid.codec` offer it, otherwise H.264; `h264` and `h265` force one.
- Debug log off by default, with three levels (`misc.log`).
- Keyboard and mouse.
- ARexx port.
- MUI or ReAction interface, with locale support.

## Requirements

On the Amiga:

- PiStorm32 with a PI4/CM4 running Emu68 1.1 beta.
- AmigaOS 3.x, Picasso96 and a 32-bit Workbench.
- A TCP/IP stack with bsdsocket.library. Tested with Roadshow and Miami.
- In the Pi's `config.txt`:
  ```
  dtoverlay=videocore,mem=64
  dtoverlay=cma,size=16
  ```
  The first line is the Picasso96 video memory: 1080p at 32 bits needs 64 MB for the triple buffer. The second is the decoder's contiguous memory.
- Installed: videocodec.library 0.5 or newer, with videocore.codec and vchiq.device (emu68-driver-stack).
- Picasso96API.library.
- AmiSSL v6 (6.1).
- opusfile.library 1.0.
- MUI 3.8 or ReAction (AmigaOS 3.2): the interface.
- Guigfx.mcc and png.datatype: the cover art.
- AHI: only for sound through AHI.
- lowlevel.library: game pads on the Amiga ports.
- Neptune: for USB devices (game pad, keyboard, mouse).
- Optional, only for H.265: `rpivid.codec` (emu68-driver-stack).

I have not tested minimum versions: I used the latest of everything.

On the PC:

- Sunshine (tested with 7.1.431). For H.265, a server that offers HEVC.
- Same network as the Amiga. Tested over a cable and over Wi-Fi.
- Ports open in the firewall: TCP 47984, 47989, 47990 and 48010; UDP 47998, 47999 and 48000. To find the server by itself, mDNS (UDP 5353).

## Game pads

GIP plugin, the protocol of the Xbox One pads and compatibles, with the Neptune USB stack. Tested only with model 1537 and Neptune 6.3, with rumble.

`lowlevel.library` plugin (Amiga joysticks and pads): not tested.

## Limits

- In a window at 1080p there can be tearing and more CPU use.
- The keyboard is sent by position, with the PC's symbols.
- To unpair, delete the client in Sunshine's web page.

## Building

See [docs/en/BUILDING.md](docs/en/BUILDING.md). The technical documents are in English in `docs/en/` and in Spanish in `docs/`; the code comments are in Spanish.

## Source code and downloads

Source code, issue tracker and releases (`.lha`): <https://github.com/anubis-efl/Moonlight-Amiga>

## What's new in 0.5

- Audio and video run in their own task instead of the main one.
- New option (`audio.ahiswap`) to swap the left and right channels in AHI.
- With the MUI interface, the windowed video follows the main window if it moves to another screen, without stopping the decoding.
- Minor cosmetic changes.

## What's new in 0.4

- H.265 support. `video.codec=auto` picks it if the server and `rpivid.codec` offer it; otherwise H.264.
- Statistics show the active codec.
- Log off by default: `misc.log` = `off`, `events` or `all`.
- The bad-connection warning in a window no longer opens a pop-up window.

Details in [CHANGELOG-en.md](CHANGELOG-en.md).

## Credits

Direction and testing: Anubis. Code: Claude.

## Thanks

Thanks to Claude Schwarz and Michal Schulz, for creating PiStorm and Emu68, and to everyone who works with them.

To 70lk13n and Ferrán García.

To rondoval, for `videocodec.library`, its drivers and the Neptune USB stack, based on Poseidon, by Chris Hodges and the AROS Development Team.

To the AmigaOS development team, for keeping the system alive.

System and graphics:

- Alexander Kneer and Tobias Abt, for Picasso96.
- Stefan Stuntz, for MUI, and Thore Böckelmann and Jens Maus, who maintain it.
- Matthias Bethke, for Guigfx.mcc, and TEK neoscientists, for guigfx.library and render.library.

Network:

- Olaf Barthel, for Roadshow.
- Holger Kruse (Nordic Global), for Miami.
- AmiTCP/IP Group, for AmiTCP.
- AmiSSL Open Source Team, for AmiSSL.

Sound:

- Martin Blom, for AHI.
- Xiph.Org, for libopus, libogg and opusfile, and Matthias Münch, for opusfile.library.

Moonlight:

- moonlight-stream, for moonlight-common-c.
- Lee Salzman, for ENet.
- Joseph Calderon, for nanors.

## Licence

Moonlight-Amiga is free software under the **GNU General Public License, version 3** (GPLv3): you can use it, study it, change it and share it. If you distribute a modified version, it has to stay under the GPLv3 and come with its source code. It is provided as it is, without warranty. The full text is in [`COPYING`](COPYING).

The third-party components that are built together with the program keep their own licence:

| Component | Licence |
|---|---|
| moonlight-common-c | GPLv3 (with the app-store distribution exception in its `LICENSE.txt`) |
| ENet | MIT |
| nanors | MIT |

Copyright notices and details are in [`NOTICE`](NOTICE).
