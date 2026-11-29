# Compilación y release

Versión del documento: 0.1.30 (17.11.2026)

Cómo se compila el proyecto y qué sale de ello. **El `Makefile.mk` todavía no
se ha ejecutado con vbcc**; lo que aquí se describe es lo que está escrito.

---

## 1. Herramientas

| Qué | Cuál |
|---|---|
| Compilador | vbcc, objetivo `+aos68k` |
| Intérprete | MSYS2 (bash, GNU make, `tee`, `cp`, `find`) |
| Cabeceras del sistema | NDK 3.2 (`Include_H`) |
| CPU de los binarios | 68020 (`CPU=68020`); se puede cambiar en la línea de órdenes |
| Optimización | `-O1` en todo; `OPT_HOT` (por omisión `-O1`) manda en el núcleo, `nanors`, la sesión y `mlstream`: `make clean` y `make OPT_HOT="-O2 -speed"` para probar más velocidad (0.1.224; medido en 0.1.225: sin ganancia, se queda -O1) |

Si la configuración `+aos68k` de vbcc ya sabe dónde están las cabeceras del
NDK no hay que hacer nada. Si no, se da la ruta al llamar:

```
make -f Makefile.mk log
```

### Qué hace falta para compilar (0.3.32)

El proyecto **no incluye** ningún SDK ni fuentes de terceros: cada quien los
consigue por su cuenta. El `Makefile.mk` los busca por omisión en la carpeta
`ext/` (variable `EXT`), con esta forma; `make -f Makefile.mk deps` comprueba
qué hay y qué falta, sin compilar nada.

| Variable | Por omisión | Qué es |
|---|---|---|
| `NDK_INC` | `ext/NDK3.2/Include_H` | NDK 3.2 (vacía si la configuración de vbcc ya lo conoce) |
| `MUI_INC` | `ext/MUI/Developer/C/Include` | SDK de MUI 3.8 |
| `GG_INC` | `ext/MCC_Guigfx/Developer/C/Include` | SDK de Guigfx.mcc (`MUI/Guigfx_mcc.h`) |
| `VC_INC` | `ext/emu68-vchiq-library-0.5/videocodec/include` | `libraries/videocodec.h` (emu68-vchiq-library 0.5) |
| `P96_INC` | `ext/Picasso96Develop/Include` | SDK de Picasso96 |
| `AHI_INC` | `ext/AHI/Developer/include/C` | SDK de AHI 4 |
| `RS_INC` | `ext/Roadshow-SDK-1.8/netinclude` | `netinclude` del SDK de Roadshow (no se mezcla con las demás cabeceras) |
| `AMISSL_INC` | `ext/AmiSSL/Developer/include` | SDK de AmiSSL 6.1 |
| `CORE_DIR` | `ext/moonlight-common-c` | moonlight-common-c (rama master) **con sus submódulos**: `enet` y `nanors` |
| `ENET_DIR` | `$(CORE_DIR)/enet` | ENet (viene con moonlight-common-c) |

Más vbcc con el objetivo `+aos68k` en el `PATH` (o `VBCC_DIR`), y MSYS2 con
GNU make.

Si algo está en otro sitio, se da en la línea de órdenes
(`make -f Makefile.mk NDK_INC=/d/ruta/NDK3.2/Include_H`) o, para que quede en
una máquina, en un fichero `Makefile.mk.local` junto al `Makefile.mk`. Ese
fichero es opcional, **no se versiona ni se publica** (está en `.gitignore`) y
es donde cada desarrollador pone las rutas de su equipo; el del autor lleva las
suyas. Con `EXT = /d/mis/sdk` basta si las subcarpetas tienen los nombres de la
tabla.

Dónde está cada uno y qué versión se usó: [DEPENDENCIAS.md](DEPENDENCIAS.md), apartado 2.

## 2. Objetivos

Siempre desde la carpeta de la versión.

| Orden | Qué hace |
|---|---|
| `make -f Makefile.mk` | compila todo (`all`) |
| `make -f Makefile.mk log` | compila todo; la salida se ve en pantalla según avanza y además queda en `build.log` |
| `make -f Makefile.mk release` | compila todo y prepara `release/` |
| `make -f Makefile.mk log release` | prepara la release dejando registro |
| `make -f Makefile.mk check` | solo comprueba las cabeceras públicas |
| `make -f Makefile.mk clean` | borra `build/`, `release/` y `build.log` |

La compilación es siempre detallada: make muestra cada orden y `vc` se llama
con `-v`.

### `log`

Lanza la compilación y pasa su salida por `tee`: se ve en pantalla en el
momento y se guarda en `build.log`, errores incluidos. Si la compilación
falla, `make` termina con error y lo dice; el registro queda para mirarlo.
Cada ejecución sobrescribe el `build.log` anterior.

### `release`

Crea `release/` **dentro de la carpeta de la versión**, borrando antes la que
hubiera, para que nunca se cuele un binario de una compilación anterior.

## 3. Qué hay en `release/`

Un cajón que se copia tal cual al Amiga:

```
release/
  Moonlight/
    Moonlight               el programa
    LEEME.txt               qué es cada cosa y qué hace falta
    CHANGELOG.md
    VERSION
    libs/                   bibliotecas que se redistribuyen con el programa
    Plugins/                los plugins: todos con la extensión .mlplug
    catalogs/               traducciones
```

El programa busca sus plugins solo en `PROGDIR:Plugins` y sus bibliotecas
propias primero en `PROGDIR:libs`, así que el cajón funciona sin instalar nada
en `LIBS:`.

**En la 0.1.2 todavía no hay binarios**: la release contiene `LEEME.txt`,
`CHANGELOG.md` y `VERSION`, y las carpetas vacías.

### Lo que no va en la release

Las bibliotecas del sistema y las de terceros que cada uno instala por su
cuenta (Picasso96, AHI, AmiSSL, la pila TCP/IP, `videocodec.library` y sus
decodificadores, MUI). `LEEME.txt` dirá cuáles hacen falta.

`opusfile.library` es de licencia BSD y hay una por CPU; cuando existan los
plugins de audio se decidirá si se incluye en `libs/` o se pide instalarla.

## 4. Cómo se añade un binario

En la versión que lo crea:

1. Escribir su regla de compilación en `Makefile.mk`, con el resultado en
   `build/`.
2. Apuntarlo en la lista que le toca:

   | Lista | Para qué | Dónde acaba |
   |---|---|---|
   | `PROGRAMS` | ejecutables | `Moonlight/` |
   | `PLUGINS` | plugins (`.mlplug`) | `Moonlight/Plugins/` |
   | `LIBS` | bibliotecas que se redistribuyen | `Moonlight/libs/` |
   | `CATALOGS` | catálogos | `Moonlight/catalogs/` |
   | `TEXTS` | textos para el usuario | `Moonlight/` |

3. Nada más: `all` lo compila y `release` lo copia.

## 5. Lo que genera la compilación

`build/`, `release/` y `build.log`. Ninguno se copia a la versión siguiente
ni entra en un repositorio (`.gitignore`).


## Rutas

Las rutas del NDK 3.2 y del SDK de MUI 3.8 están escritas en `Makefile.mk` (`DOCS`, `NDK_INC`, `MUI_INC`) para esta máquina; basta con `make -f Makefile.mk log` o `log release`. Para otra máquina se crea `Makefile.mk.local` con las variables que cambian (también `VBCC_DIR`, solo si el entorno no tiene ya vbcc configurado).
