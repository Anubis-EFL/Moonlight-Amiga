# Dependencies

Document version: 0.1.4 (16.11.2026). *[Versión en español](../DEPENDENCIAS.md)*

Everything the project needs that is not its own: what it is, what it is for,
whether it is already in the project's folder, and which rules it brings.

---

## 1. To run (on the Amiga)

| Library | What for | Who opens it | In `doc/`? |
|---|---|---|---|
| `videocodec.library` 0.5 | decoding video | `videocodec.mlplug` | sources yes; binaries in emu68-driver-stack |
| `videocore.codec` | H.264 through the VideoCore | `videocodec.library` | same |
| `rpivid.codec` | H.265 through the PI4/CM4's HEVC block (optional; "Find dependencies" looks for it in `LIBS:videocodec/`) | `videocodec.library` | **no** |
| `vchiq.device` | link with the VideoCore | `videocore.codec` | sources yes |
| `cma.resource` (a resource of the Emu68 ROM, `dtoverlay=cma`) | memory shared with the VideoCore | `vchiq.device` (the video library) | sources yes (README and developer-guide) |
| `Picasso96API.library` | RTG screen | `videocodec.mlplug` | no (part of the RTG system) |
| `opusfile.library` 1.0 | decoding Opus | `ahi.mlplug`, `paula.mlplug` | yes, with its five builds |
| AHI (`ahi.device`) | playing audio through AHI | `ahi.mlplug` | no |
| `audio.device` | playing audio through Paula | `paula.mlplug` | part of AmigaOS |
| `videocore.audio` | AHI output through HDMI | AHI | sources yes |
| `bsdsocket.library` | network | protocol core | no (provided by the TCP/IP stack) |
| AmiSSL v6 (`amisslmaster.library`) | encryption, certificates, HTTPS | protocol core | SDK 6.1 in `AmiSSL\Developer` |
| `iffparse.library` | preferences file | `Moonlight` | part of AmigaOS |
| `lowlevel.library` | game pads | `lowlevel.mlplug` | part of AmigaOS |
| `muimaster.library` 3.8 | graphical interface, MUI flavour | `mui.mlplug` | SDK yes |
| ReAction (`window.class`, `layout.gadget`, `button.gadget`, `string.gadget`, `integer.gadget`, `chooser.gadget`, `checkbox.gadget`, `clicktab.gadget`, `virtual.gadget`, `label.image`) | graphical interface, ReAction flavour (AmigaOS 3.2) | `reaction.mlplug` | NDK 3.2 yes |
| `expat.library` | the server's XML | protocol core | no; to be decided (D-4) |
| `Guigfx.mcc` | the applications' cover art | `mui.mlplug` | no |
| `png.datatype` | reading the PNG covers | program (thumbnails) | no (part of the system) |
| `VideoCore.card` 1.5 | Picasso96 driver for the Pi's video output | Picasso96 | no (only its behaviour is documented) |
| Roadshow (TCP/IP stack) | network; it is the stack the program has been tested with | `bsdsocket.library` | SDK 1.8 in `Roadshow-SDK-1.8` |
| Neptune USB stack | USB of the Xbox One pad | `gip.mlplug` | sources in `neptune-usb-stack` |

## 2. To build (on the PC)

| What | Where it is | Note |
|---|---|---|
| Compiler | vbcc (target `+aos68k`), from MSYS2 | decided; see [BUILDING.md](BUILDING.md) |
| NDK 3.2 | `NDK3.2` | headers in `Include_H`, SFD in `SFD` |
| MUI 3.8 SDK | `MUI\Developer` | headers in `C/Include` |
| Picasso96 3.6.0 SDK | `Picasso96Develop` | `Include/libraries/Picasso96.h`, with `clib`, `inline`, `pragmas`, `proto`, `fd` and autodocs. CC-BY licence: its origin must be credited |
| AHI 4 SDK | `AHI\Developer` | `include/C/devices/ahi.h` (the Makefile's `AHI_INC` path; no stubs need to be generated, the device interface is used) and `clib`; the `pragmas` and `proto` it brings are for SAS/C, Storm and old GCC: for vbcc they have to be generated from `include/FD/ahi_lib.fd`. It has examples (`examples/Device/PlayTest`, `examples/Low-level/DoubleBuffer`) and the source of the Paula driver |
| Native audio | `NDK3.2/Include_H/devices/audio.h` | present |
| AmiSSL 6.1 | `AmiSSL\Developer` | the **packaged SDK** (6.1): `include`, `sfd`, `fd`, `lib/AmigaOS3` (`libamisslauto.a`, `libamisslstubs.a`), `Examples` and `README-SDK`, already read. `amissl-master` stays only as reference sources |
| Network SDK (Roadshow 1.8) | `Roadshow-SDK-1.8` | `netinclude` is kept **apart** from the compiler's headers and added with its own `-I` (its `netinclude.readme` says so) |
| opusfile SDK | `doc/opusfile/SDK` (and a copy in `opusfile`) | `proto`, `clib`, `inline`, `fd`, `lvo`, SFD and the original Opus headers |
| videocodec headers | `doc/emu68-vchiq-library-0.5/videocodec/include` and `sfd` | `proto`, `clib`, `inline` and `pragmas` have to be generated from the SFD, or taken from the emu68-driver-stack archive (`Developer/include`) |
| Header generator from SFD or FD | **to be chosen** (`fd2pragma` is the one the Picasso96 SDK names) | for our own plugins, videocodec and AHI |

## 3. Sources the project starts from

| What | Where | State |
|---|---|---|
| Moonlight Embedded 2.7.1 | `doc/moonlight-embedded-2.7.1` | complete, except its submodules |
| moonlight-common-c (master branch) | `moonlight-common-c` | **complete**: it is a git clone with its submodules. It is the good copy; the one in `moonlight-common-c-master` (from the ZIP) has no submodules and is not used |
| ENet (modified version from moonlight-common-c, `moonlight` branch) | `moonlight-common-c/enet` | **present**. It has `unix.c` and `win32.c`; for the Amiga its equivalent on top of `bsdsocket.library` is needed |
| nanors (error correction) | `moonlight-common-c/nanors` | **present**. The core only uses `rs.c`, `deps/obl/oblas_common.c` and `deps/obl/oblas_lite.c` |
| `rpivid.codec` README (H.265) | emu68-driver-stack | **missing** |
| SDL_GameControllerDB | `third_party/SDL_GameControllerDB` | empty; not needed in the 0.1 series |
| h264bitstream | `third_party/h264bitstream` | yes |

The moonlight-common-c README warns that only the ENet version it carries as a
submodule is valid; the clone has it at the right revision.

## 4. Rules that the third-party `.md` files bring

Read in 0.1. They apply when their content is used or touched.

### `doc/emu68-vchiq-library-0.5/AGENTS.md` (and `CLAUDE.md`, which points to it)

Its rules are for whoever changes that library. This project does not change it,
it uses it. These obligations come from it:

- **Never put GPL code in it.** It is BSD-3-Clause. This project's video plugin
  lives outside it and only includes `libraries/videocodec.h`, like any program.
- **The video plugin starts from example 2 of the header** (full screen).
- **`VPUPlay` is a measuring bench, not a player.** It serves as a reference
  for the page flip in full screen.
- **Do not rely on the decoder rejecting a stream**: past its limits it gives bad
  pictures or none, without warning. The limits are respected when negotiating
  with the server.
- **Its ABIs only grow at the end**, and `Size` is checked with
  `VC_HAS_FIELD()` before reading a new field. `VC_CodecOfTag()` and
  `VCA_CodecTag` only exist since 0.5: check `lib_Version` and
  `lib_Revision` before using them.
- **Only a Process opens `videocodec.library`**, not a Task, because it looks
  for its decoders on disk.
- If a change to that library is ever proposed: build in its container, zero
  warnings, kernel-doc style function comments, documents in ASCII, and git is
  kept by its author.

### `doc/emu68-vchiq-library-0.5/developer-guide.md` and `README.md`

The limits in section 5 of the specification and the `config.txt` settings that
are needed come from there.

### `doc/moonlight-embedded-2.7.1/.github/CONTRIBUTING.md`

Rules for sending changes to Moonlight Embedded: same style as the rest of the
code and minimal changes, without touching whitespace. They only apply if a
patch is ever sent to them.

### `doc/opusfile/opusfile.readme`

- Install the library for the right CPU; the 68040 one not on a 68060.
- The callback functions that are passed to it use the C convention with
  arguments on the stack.
- `opus_decoder_ctl()` is exported as `...ctlA()`; the compatibility header
  fixes it by itself.

### `moonlight-common-c-master/README.md`

It requires the ENet version of its submodule: it has changes that break
compatibility with any other.

### `AmiSSL/Developer/README-SDK` (SDK 6.1) and `amissl-master/README.md`

Summary of use for this project:
`amisslmaster.library` is opened, `OpenAmiSSLTags()` gives `AmiSSLBase` and
`AmiSSLExtBase`, and each process does `InitAmiSSL()`/`CleanupAmiSSL()`.

- AmiSSL v6 is based on OpenSSL 4.x and asks for a 68020 or better.
- The AmiSSL library is never opened directly: `amisslmaster.library` is
  opened, and it chooses the right version. The detail is in
  `dist/README-SDK`.
- An application's private keys go in `AmiSSL:Private` and its certificates in
  `AmiSSL:UserCerts`. This affects where to keep the pairing keys (preference
  `misc.keydir`): to be decided when that part is reached.
- Apache 2.0 licence.

### `Picasso96Develop/P96Develop.readme`

Depending on the compiler, `Include/clib` plus `Include/pragmas` or
`Include/inline` are needed. Distributed under CC-BY.

### `Roadshow-SDK-1.8/netinclude.readme`

Do not mix `netinclude` with the compiler's headers: it spoils both. It is left
in its folder and added with `-I`.

### AmigaGuide, Shell and ARexx documentation

These are specifications of AmigaGuide, the Shell and ARexx. They do not affect
this project, except if the ARexx port is added (D-6).

## mathieee*.library (since 0.1.35)

The core (moonlight-common-c) uses `float`/`double` (mouse scaling in
InputStream, SdpGenerator, ControlStream). vbcc generates calls to
`mathieeesingbas.library`, `mathieeedoubbas.library` and
`mathieeedoubtrans.library` when linking with `-lmieee`. They are standard
AmigaOS 3.x libraries (in LIBS:), shared, and do not require an FPU. Without
them the program does not start. (Not tested on the Amiga.)

## AmiSSL 6 (since 0.1.37)

- It needs `amisslmaster.library` v5 or newer and `amissl_v*.library` in `LIBS:`
  (the AmiSSL 6.1 installer). **Exactly 6.1 or later is needed** (with a 5.x
  `open` fails). The encryption layer uses it (`plat_crypto.c`,
  `plat_amissl.c`); since 0.1.39 the core does too (`initializePlatform` opens
  AmiSSL).
- SDK headers in `AmiSSL/Developer/include` (`AMISSL_INC`).
- Built with `-DAMISSL_NO_STATIC_FUNCTIONS`. `libamisslstubs.a` is not linked.
