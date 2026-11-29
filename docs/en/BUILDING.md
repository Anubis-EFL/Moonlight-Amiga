# Building Moonlight-Amiga

*[Versión en español](../COMPILACION.md) (older and longer; this page is the reference.)*

## 1. Tools

| What | Which |
|---|---|
| Compiler | vbcc, target `+aos68k` |
| Shell | MSYS2 (bash, GNU make, `tee`, `cp`, `find`) |
| System headers | NDK 3.2 (`Include_H`) |
| Binaries' CPU | 68020 (`CPU=68020`); can be changed on the command line |
| Optimisation | `-O1` everywhere. `OPT_HOT` (default `-O1`) controls the core, `nanors`, the session and `mlstream`: `make clean` and then `make OPT_HOT="-O2 -speed"` to try more speed (measured: no gain, so it stays at `-O1`) |

Python 3 is only needed for `make -f Makefile.mk strings`, which regenerates `src/stream/mlstrings.h` from `catalogs/Moonlight.cd`.

If vbcc's `+aos68k` configuration already knows where the NDK headers are, you do not need to do anything. Otherwise, give the path when you call make (see below).

## 2. What you need to bring

The project does **not** include any SDK or third-party sources: you get them yourself. `Makefile.mk` looks for them by default in the `ext/` folder (variable `EXT`), laid out like this. `make -f Makefile.mk deps` checks what is there and what is missing, without building anything.

| Variable | Default | What it is |
|---|---|---|
| `NDK_INC` | `ext/NDK3.2/Include_H` | NDK 3.2 (leave it empty if vbcc's configuration already knows it) |
| `MUI_INC` | `ext/MUI/Developer/C/Include` | MUI 3.8 SDK |
| `GG_INC` | `ext/MCC_Guigfx/Developer/C/Include` | Guigfx.mcc SDK (`MUI/Guigfx_mcc.h`) |
| `VC_INC` | `ext/emu68-vchiq-library-0.5/videocodec/include` | `libraries/videocodec.h` (emu68-vchiq-library 0.5) |
| `P96_INC` | `ext/Picasso96Develop/Include` | Picasso96 SDK |
| `AHI_INC` | `ext/AHI/Developer/include/C` | AHI 4 SDK |
| `RS_INC` | `ext/Roadshow-SDK-1.8/netinclude` | `netinclude` of the Roadshow SDK (kept apart from the other headers) |
| `AMISSL_INC` | `ext/AmiSSL/Developer/include` | AmiSSL 6.1 SDK |
| `CORE_DIR` | `ext/moonlight-common-c` | moonlight-common-c (master branch) **with its submodules**: `enet` and `nanors` |
| `ENET_DIR` | `$(CORE_DIR)/enet` | ENet (it comes with moonlight-common-c) |

Plus vbcc with the `+aos68k` target in your `PATH` (or `VBCC_DIR`), and MSYS2 with GNU make.

If something is somewhere else, say so on the command line:

```
make -f Makefile.mk NDK_INC=/d/path/NDK3.2/Include_H
```

or, to make it stick on one machine, copy `Makefile.mk.local.example` to `Makefile.mk.local`, next to `Makefile.mk`, and put your paths in it. That file is optional and is not versioned (it is in `.gitignore`). If all the SDKs live in one folder with the subfolder names of the table, `EXT = /d/my/sdk` is enough.

Where to get each one and which version was used: [DEPENDENCIES.md](DEPENDENCIES.md), section 2.

Without the SDKs, `make` fails with messages such as "No rule to make target 'build/enet_callbacks.o'". Run `deps` first.

## 3. Targets

Always from the root of the project.

| Command | What it does |
|---|---|
| `make -f Makefile.mk deps` | checks that the SDKs, the third-party sources and the compiler are where the variables say |
| `make -f Makefile.mk` | builds everything (`all`) |
| `make -f Makefile.mk log` | builds everything; the output shows on screen as it goes and is also saved in `build.log` |
| `make -f Makefile.mk strings` | regenerates `src/stream/mlstrings.h` after changing `catalogs/Moonlight.cd` |
| `make -f Makefile.mk release` | builds everything and prepares `release/` |
| `make -f Makefile.mk public` | builds everything and prepares `public/`: only what is needed to use the program |
| `make -f Makefile.mk clean` | deletes `build/`, `release/`, `public/` and `build.log` |

The build is always verbose: make shows every command and `vc` is called with `-v`. `log` can go together with another target (`make -f Makefile.mk log public`). If the build fails, `make` ends with an error and the log stays for you to read; each run overwrites the previous `build.log`.

## 4. What `public/` holds

A drawer you copy as it is to the Amiga:

```
public/
  Moonlight.info
  Moonlight/
    Moonlight               the program
    Plugins/                the .mlplug plugins
    Catalogs/               the compiled catalogs (one folder per language)
    Catalogs/Source/        the example for translating into another language
    Install/                the installers, one per language
    Docs/                   guides, summaries and COPYING
    (icons)
```

`make public` does not create the `.lha`: that is done afterwards, with the tool of your choice.

The program looks for its plugins only in `PROGDIR:Plugins`, so the drawer works without installing anything in `LIBS:`.

`release/` is the same drawer for internal use: it also holds `CHANGELOG.md` and the `.cd` and `.ct` catalog sources.

What is not in the drawer: the system libraries and the third-party ones that each person installs (Picasso96, AHI, AmiSSL, the TCP/IP stack, `videocodec.library` and its codecs, MUI). The readme says which ones are needed.

## 5. Catalogs

The compiled catalogs (`Catalogs/<language>/Moonlight.catalog`) are made on the Amiga with CatComp from the NDK. From the root of the project:

```
execute tools/MakeCatalogs
```

The script uses relative paths, so it must be run from the root. The texts are in `catalogs/Moonlight.cd` (Spanish, built into the program) and in `catalogs/*.ct` (the translations); `catalogs/english.ct` is the example for adding a language, and `docs/IDIOMAS.md` explains it (in Spanish).

## 6. What the build leaves behind

`build/`, `release/`, `public/` and `build.log`. None of them goes into the repository (`.gitignore`).
