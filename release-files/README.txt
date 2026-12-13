Short:        Moonlight game streaming client (beta)
Uploader:     god@inpu.es (Anubis)
Author:       Anubis (direction and testing), Claude (code)
Type:         comm/net
Version:      0.5
Architecture: m68k-amigaos >= 3.0.0
Requires:     PiStorm32+PI4/CM4 with Emu68 1.1 beta, Picasso96, MUI 3.8 or ReAction, AmiSSL 6, videocodec.library, opusfile.library, TCP/IP stack
Distribution: Aminet

Moonlight-Amiga 0.5 (13.12.2026)

Moonlight client for the Amiga, compatible with Sunshine: it lets you use
the desktop and play the games of a PC remotely from the Amiga, with
low-latency picture and sound.

WARNING: it needs an Amiga with a PiStorm32 and a PI4/CM4 running Emu68 1.1
beta.

I have tested it on an A1200 with a PiStorm32 and a CM4 running Emu68 1.1
beta, over a cable, against a PC with Sunshine. It should also work with
GeForce Experience, but I have not tried it.

This is a beta: it has bugs and no warranty. The details are in the guide:
Moonlight_en.guide (open it with MultiView). Also in Spanish, German, French
and Italian (Moonlight.guide, Moonlight_de.guide, Moonlight_fr.guide,
Moonlight_it.guide).

What it does

  - Pairs with the server and shows its applications.
  - Starts the session full screen or in a Workbench window.
  - Sound through Paula or AHI.
  - H.264 and H.265 video.
  - Keyboard and mouse.
  - ARexx port.
  - MUI or ReAction interface, with locale support.

What is new in 0.5

  - Audio and video run in their own task instead of the main one.
  - New option (audio.ahiswap) to swap the left and right channels in AHI.
  - With the MUI interface, the windowed video follows the main window if it
    moves to another screen, without stopping the decoding.
  - Minor cosmetic changes.

What is new in 0.4

  - H.265 support. video.codec=auto picks H.265 if rpivid.codec is installed
    and the server offers HEVC, otherwise H.264. h264 always asks for H.264;
    h265 asks for H.265 and, if it cannot, uses H.264 and says so on screen.
  - The statistics show the active codec.
  - MLStream.log is off by default. Set misc.log to events or all to write
    it.
  - In a window, the bad-connection warning is only the red line over the
    video, with no pop-up window.
  - "Find dependencies..." also looks for rpivid.codec.

Requirements

  On the Amiga:

  - PiStorm32 with a PI4/CM4 running Emu68 1.1 beta.
  - AmigaOS 3.x, Picasso96 and a 32-bit Workbench.
  - A TCP/IP stack with bsdsocket.library. Tested with Roadshow and Miami.
  - In the Pi's config.txt (the first line is the Picasso96 video memory:
    1080p at 32 bits needs 64 MB for the triple buffer; the second is the
    decoder's contiguous memory):
        dtoverlay=videocore,mem=64
        dtoverlay=cma,size=16
  - videocodec.library 0.5 or newer, with videocore.codec and vchiq.device
    (emu68-driver-stack).
  - rpivid.codec (emu68-driver-stack): only for H.265 (used by video.codec=auto or h265).
  - Picasso96API.library.
  - AmiSSL v6 (6.1).
  - opusfile.library 1.0.
  - MUI 3.8 or ReAction (AmigaOS 3.2): the interface.
  - Guigfx.mcc and png.datatype: the cover art.
  - AHI: only for sound through AHI.
  - lowlevel.library: game pads on the Amiga ports.
  - Neptune: for USB devices (game pad, keyboard, mouse).

  I have not tested minimum versions: I used the latest of everything.

  On the PC:

  - Sunshine (tested with 7.1.431). For H.265, a server that offers HEVC.
  - Same network as the Amiga. Tested over a cable and over Wi-Fi.
  - Ports open in the firewall: TCP 47984, 47989, 47990 and 48010; UDP
    47998, 47999 and 48000. To find the server by itself, mDNS (UDP 5353).

Game pads

  - GIP plugin, the protocol of the Xbox One pads and compatibles, with the
    Neptune USB stack. Tested only with model 1537 and Neptune 6.3, with
    rumble.
  - lowlevel.library plugin (Amiga joysticks and pads): not tested.

Limits

  - In a window at 1080p there can be tearing and more CPU use.
  - The keyboard is sent by position, with the PC's symbols.
  - To unpair, delete the client in Sunshine's web page.

Installation

  Open the icon of your language in the Install drawer (or copy the whole
  drawer by hand, plugins included: the Plugins/ folder must sit next to
  "Moonlight"). Then click the Moonlight icon and the main window opens.
  To pair, type the PIN in Sunshine's web page (https://PC-IP:47990, PIN
  tab).

From the Shell the program takes arguments (HOST, WINDOW, VERBOSE, SET,
SAVE...); the guide lists them all.

Shortcuts (with keyboard and mouse captured)

  Ctrl+Alt+Shift+Q    quits the stream
  Ctrl+Alt+Shift+R    releases the mouse in window mode
  Ctrl+Alt+Shift+S    shows or hides the statistics

If something fails, the guide says which logs to send: MLStream.log (off by
default: turn it on with misc.log=all) and, with "SetEnv MLPLUGDEBUG 1",
MLPlug.log. Never send client.key.

Contents

  Moonlight               the program
  Plugins/                the .mlplug plugins (required)
  Catalogs/               translations (English, German, French, Italian)
  Catalogs/Source/        the example for translating into another language
  Install/                the installer, one per language
  Docs/                   guides and summaries, in each language

Credits

Direction and testing: Anubis. Code: Claude.

Licence: GNU GPL version 3 (the text is in Docs/COPYING). Source code:
moonlight-amiga-src.lha.

Thanks

Thanks to Claude Schwarz and Michal Schulz, for creating PiStorm and Emu68,
and to everyone who works with them.

To 70lk13n and Ferrán García.

To rondoval, for videocodec.library, its drivers and the Neptune USB stack,
based on Poseidon, by Chris Hodges and the AROS Development Team.

To the AmigaOS development team, for keeping the system alive.

System and graphics:
  - Alexander Kneer and Tobias Abt, for Picasso96.
  - Stefan Stuntz, for MUI, and Thore Boeckelmann and Jens Maus, who
    maintain it.
  - Matthias Bethke, for Guigfx.mcc, and TEK neoscientists, for
    guigfx.library and render.library.

Network:
  - Olaf Barthel, for Roadshow.
  - Holger Kruse (Nordic Global), for Miami.
  - AmiTCP/IP Group, for AmiTCP.
  - AmiSSL Open Source Team, for AmiSSL.

Sound:
  - Martin Blom, for AHI.
  - Xiph.Org, for libopus, libogg and opusfile, and Matthias Muench, for
    opusfile.library.

Moonlight:
  - moonlight-stream, for moonlight-common-c.
  - Lee Salzman, for ENet.
  - Joseph Calderon, for nanors.
