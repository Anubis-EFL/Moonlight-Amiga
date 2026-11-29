# Moonlight-Amiga: guide for whoever works on the code

*[Versión en español](../DESARROLLO.md)*

The README (the one read by whoever installs the program) is [README-en.md](../../README-en.md) (in Spanish: [README.md](../../README.md)); this is the map of the source tree and how to build it. It used to be in the README.

## Where to start reading

1. [SPECIFICATION.md](SPECIFICATION.md): what it is going to do and with which limits.
2. [ARCHITECTURE.md](ARCHITECTURE.md): which pieces it is split into.

The rest: [plugin API](PLUGIN_API.md), [INTERFACES](INTERFACES.md), [PREFERENCES](PREFERENCES.md), [DEPENDENCIES](DEPENDENCIES.md), [BUILDING](BUILDING.md), [VERSIONING](VERSIONING.md), [CHANGELOG](../../CHANGELOG.md).

## Contents

```
Moonlight-Amiga/
  README.md  README-en.md  CHANGELOG.md  VERSION
  Makefile.mk
  docs/               specifications (Spanish; the English ones are in docs/en/)
  src/                the program: preferences, plugin loader, preferences editor
  src/net/            HTTP client, serverinfo (H2) and TLS with a client certificate (I3a)
  src/pair/           client certificate, signatures, SHA and AES-ECB (I1)
  src/stream/         streaming session (J4), shared by Moonlight, frame queue and timer (J3)
  src/plat/           the core's platform layer (time, threads, mutex, atomics); core/amiga/ holds its headers
  tools/              gencore.sh (prepares the core for vbcc), mkstrings.py (generates the texts) and MakeCatalogs (catalogs)
  plugins/            the plugins: common/ (skeleton), mui/, videocodec/, audio/ (ahi and paula) and intuition/ (input)
  include/moonlight/  public headers: version, types, preferences, plugins
  sfd/                the plugins' function tables
  release-files/      fixed texts of the release: guides (.guide) and readmes in es, en, de, fr, it, Aminet files and installers
```

## Building

With vbcc from MSYS2, in the project folder:

```
make -f Makefile.mk log        builds, shows on screen and is kept in build.log
make -f Makefile.mk release    builds and prepares release/ to move to the Amiga
```

The whole detail is in [BUILDING.md](BUILDING.md).
