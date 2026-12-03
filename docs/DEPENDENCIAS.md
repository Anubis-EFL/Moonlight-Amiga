# Dependencias

Versión del documento: 0.1.4 (16.11.2026)

Todo lo que el proyecto necesita y no es suyo: qué es, para qué, si ya está
en la carpeta del proyecto y qué reglas trae.

---

## 1. Para ejecutar (en el Amiga)

| Biblioteca | Para qué | Quién la abre | ¿En `doc/`? |
|---|---|---|---|
| `videocodec.library` 0.5 | decodificar vídeo | `videocodec.mlplug` | fuentes sí; binarios en emu68-driver-stack |
| `videocore.codec` | H.264 por el VideoCore | `videocodec.library` | idem |
| `rpivid.codec` | H.265 por el bloque HEVC del PI4/CM4 (opcional; «Buscar dependencias» lo mira en `LIBS:videocodec/`) | `videocodec.library` | **no** |
| `vchiq.device` | enlace con el VideoCore | `videocore.codec` | fuentes sí |
| `cma.resource` (recurso de la ROM de Emu68, `dtoverlay=cma`) | memoria compartida con el VideoCore | `vchiq.device` (la librería de vídeo) | fuentes sí (README y developer-guide) |
| `Picasso96API.library` | pantalla RTG | `videocodec.mlplug` | no (parte del sistema RTG) |
| `opusfile.library` 1.0 | decodificar Opus | `ahi.mlplug`, `paula.mlplug` | sí, con sus cinco compilaciones |
| AHI (`ahi.device`) | reproducir audio por AHI | `ahi.mlplug` | no |
| `audio.device` | reproducir audio por Paula | `paula.mlplug` | parte de AmigaOS |
| `videocore.audio` | salida de AHI por HDMI | AHI | fuentes sí |
| `bsdsocket.library` | red | núcleo de protocolo | no (la da la pila TCP/IP) |
| AmiSSL v6 (`amisslmaster.library`) | cifrado, certificados, HTTPS | núcleo de protocolo | SDK 6.1 en `AmiSSL\Developer` |
| `iffparse.library` | fichero de preferencias | `Moonlight` | parte de AmigaOS |
| `lowlevel.library` | mandos | `lowlevel.mlplug` | parte de AmigaOS |
| `muimaster.library` 3.8 | interfaz gráfica, sabor MUI | `mui.mlplug` | SDK sí |
| ReAction (`window.class`, `layout.gadget`, `button.gadget`, `string.gadget`, `integer.gadget`, `chooser.gadget`, `checkbox.gadget`, `clicktab.gadget`, `virtual.gadget`, `label.image`) | interfaz gráfica, sabor ReAction (AmigaOS 3.2) | `reaction.mlplug` | NDK 3.2 sí |
| `expat.library` | XML del servidor | núcleo de protocolo | no; por decidir (D-4) |
| `Guigfx.mcc` | carátulas de las aplicaciones | `mui.mlplug` | no |
| `png.datatype` | leer las carátulas PNG | programa (miniaturas) | no (parte del sistema) |
| `VideoCore.card` 1.5 | controlador de Picasso96 para la salida de vídeo de la Pi | Picasso96 | no (solo se documenta su comportamiento) |
| Roadshow (pila TCP/IP) | red; es la pila con la que se ha probado | `bsdsocket.library` | SDK 1.8 en `Roadshow-SDK-1.8` |
| Neptune USB stack | USB del mando Xbox One | `gip.mlplug` | fuentes en `neptune-usb-stack` |

## 2. Para compilar (en el PC)

| Qué | Dónde está | Nota |
|---|---|---|
| Compilador | vbcc (objetivo `+aos68k`), desde MSYS2 | decidido; ver [COMPILACION.md](COMPILACION.md) |
| NDK 3.2 | `NDK3.2` | cabeceras en `Include_H`, SFD en `SFD` |
| SDK de MUI 3.8 | `MUI\Developer` | cabeceras en `C/Include` |
| SDK de Picasso96 3.6.0 | `Picasso96Develop` | `Include/libraries/Picasso96.h`, con `clib`, `inline`, `pragmas`, `proto`, `fd` y autodocs. Licencia CC-BY: hay que citar su origen |
| SDK de AHI 4 | `AHI\Developer` | `include/C/devices/ahi.h` (ruta `AHI_INC` del Makefile; no hace falta generar stubs, se usa la interfaz de dispositivo) y `clib`; los `pragmas` y `proto` que trae son para SAS/C, Storm y GCC antiguo: para vbcc hay que generarlos del `include/FD/ahi_lib.fd`. Trae ejemplos (`examples/Device/PlayTest`, `examples/Low-level/DoubleBuffer`) y el fuente del controlador de Paula |
| Audio nativo | `NDK3.2/Include_H/devices/audio.h` | está |
| AmiSSL 6.1 | `AmiSSL\Developer` | el **SDK empaquetado** (6.1): `include`, `sfd`, `fd`, `lib/AmigaOS3` (`libamisslauto.a`, `libamisslstubs.a`), `Examples` y `README-SDK`, ya leído. `amissl-master` queda solo como fuentes de referencia |
| SDK de red (Roadshow 1.8) | `Roadshow-SDK-1.8` | `netinclude` se mantiene **separado** de las cabeceras del compilador y se añade con su propio `-I` (lo dice su `netinclude.readme`) |
| SDK de opusfile | `doc/opusfile/SDK` (y copia en `opusfile`) | `proto`, `clib`, `inline`, `fd`, `lvo`, SFD y las cabeceras originales de Opus |
| Cabeceras de videocodec | `doc/emu68-vchiq-library-0.5/videocodec/include` y `sfd` | `proto`, `clib`, `inline` y `pragmas` hay que generarlos del SFD, o tomarlos del archivo de emu68-driver-stack (`Developer/include`) |
| Generador de cabeceras desde SFD o FD | **por elegir** (`fd2pragma` es el que nombra el SDK de Picasso96) | para los plugins propios, videocodec y AHI |

## 3. Fuentes de las que se parte

| Qué | Dónde | Estado |
|---|---|---|
| Moonlight Embedded 2.7.1 | `doc/moonlight-embedded-2.7.1` | completo, salvo sus submódulos |
| moonlight-common-c (rama master) | `moonlight-common-c` | **completo**: es un clon de git con sus submódulos. Es la copia buena; la de `moonlight-common-c-master` (del ZIP) no tiene submódulos y no se usa |
| ENet (versión modificada de moonlight-common-c, rama `moonlight`) | `moonlight-common-c/enet` | **está**. Trae `unix.c` y `win32.c`; para Amiga hace falta su equivalente sobre `bsdsocket.library` |
| nanors (corrección de errores) | `moonlight-common-c/nanors` | **está**. El núcleo solo usa `rs.c`, `deps/obl/oblas_common.c` y `deps/obl/oblas_lite.c` |
| README de `rpivid.codec` (H.265) | emu68-driver-stack | **falta** |
| SDL_GameControllerDB | `third_party/SDL_GameControllerDB` | vacío; no hace falta en la serie 0.1 |
| h264bitstream | `third_party/h264bitstream` | sí |

El README de moonlight-common-c avisa de que solo vale la versión de ENet
que trae como submódulo; el clon la trae en la revisión correcta.

## 4. Reglas que traen los `.md` de terceros

Leídos en la 0.1. Se aplican cuando se usa o se toca su contenido.

### `doc/emu68-vchiq-library-0.5/AGENTS.md` (y `CLAUDE.md`, que remite a él)

Sus reglas son para quien cambia esa biblioteca. Este proyecto no la cambia,
la usa. De ahí salen estas obligaciones:

- **Nunca meter código GPL en ella.** Es BSD-3-Clause. El plugin de vídeo de
  este proyecto vive fuera y solo incluye `libraries/videocodec.h`, como
  cualquier programa.
- **El plugin de vídeo parte del ejemplo 2 de la cabecera** (pantalla
  completa).
- **`VPUPlay` es un banco de medida, no un reproductor.** Sirve de referencia
  para el cambio de página a pantalla completa.
- **No fiarse de que el decodificador rechace un flujo**: pasado de sus
  límites da imágenes malas o ninguna, sin avisar. Los límites se respetan al
  negociar con el servidor.
- **Sus ABI solo crecen por el final** y se comprueba `Size` con
  `VC_HAS_FIELD()` antes de leer un campo nuevo. `VC_CodecOfTag()` y
  `VCA_CodecTag` solo existen desde la 0.5: comprobar `lib_Version` y
  `lib_Revision` antes de usarlos.
- **Solo un Proceso abre `videocodec.library`**, no una Tarea, porque busca
  sus decodificadores en disco.
- Si alguna vez se propone un cambio a esa biblioteca: compilación en su
  contenedor, cero avisos, comentarios de función al estilo kernel-doc,
  documentos en ASCII, y el git lo lleva su autor.

### `doc/emu68-vchiq-library-0.5/developer-guide.md` y `README.md`

De ahí salen los límites del apartado 5 de la especificación y la
configuración necesaria en `config.txt`.

### `doc/moonlight-embedded-2.7.1/.github/CONTRIBUTING.md`

Reglas para enviar cambios a Moonlight Embedded: mismo estilo que el resto
del código y cambios mínimos, sin tocar espacios. Solo aplican si algún día se
les envía un parche.

### `doc/opusfile/opusfile.readme`

- Instalar la biblioteca del CPU correcto; la de 68040 no en un 68060.
- Las funciones de retorno que se le pasen usan la convención de C con
  argumentos en la pila.
- `opus_decoder_ctl()` se exporta como `...ctlA()`; la cabecera de
  compatibilidad lo arregla sola.

### `moonlight-common-c-master/README.md`

Exige la versión de ENet de su submódulo: tiene cambios que rompen la
compatibilidad con cualquier otra.

### `AmiSSL/Developer/README-SDK` (SDK 6.1) y `amissl-master/README.md`

Resumen de uso para este proyecto :
se abre `amisslmaster.library`, `OpenAmiSSLTags()` da `AmiSSLBase` y
`AmiSSLExtBase`, y cada proceso hace `InitAmiSSL()`/`CleanupAmiSSL()`.


- AmiSSL v6 se basa en OpenSSL 4.x y pide 68020 o superior.
- Nunca se abre la biblioteca de AmiSSL directamente: se abre
  `amisslmaster.library`, que elige la versión adecuada. El detalle está en
  `dist/README-SDK`.
- Las claves privadas de una aplicación van en `AmiSSL:Private` y sus
  certificados en `AmiSSL:UserCerts`. Afecta a dónde guardar las claves del
  emparejamiento (preferencia `misc.keydir`): decidirlo al llegar a esa parte.
- Licencia Apache 2.0.

### `Picasso96Develop/P96Develop.readme`

Según el compilador hacen falta `Include/clib` más `Include/pragmas` o
`Include/inline`. Distribución bajo CC-BY.

### `Roadshow-SDK-1.8/netinclude.readme`

No mezclar `netinclude` con las cabeceras del compilador: estropea las dos.
Se deja en su carpeta y se añade con `-I`.

### Documentación de AmigaGuide, del Shell y de ARexx

Son especificaciones de AmigaGuide, del Shell y de ARexx. No afectan a este
proyecto, salvo si se añade el puerto ARexx (D-6).

## mathieee*.library (desde 0.1.35)

El nucleo (moonlight-common-c) usa `float`/`double` (escalado del raton en
InputStream, SdpGenerator, ControlStream). vbcc genera llamadas a
`mathieeesingbas.library`, `mathieeedoubbas.library` y
`mathieeedoubtrans.library` al enlazar con `-lmieee`. Son bibliotecas
estandar de AmigaOS 3.x (LIBS:), compartidas, y no exigen FPU. Sin ellas
el programa no arranca. (Sin probar en el Amiga.)

## AmiSSL 6 (desde 0.1.37)

- Necesita `amisslmaster.library` v5 o superior y `amissl_v*.library` en `LIBS:`
  (instalador de AmiSSL 6.1). **Hace falta la 6.1 exacta o posterior** (con una 5.x `open` falla). Lo usa la capa de cifrado (`plat_crypto.c`,
  `plat_amissl.c`); desde la 0.1.39 también el núcleo (`initializePlatform` abre AmiSSL).
- Cabeceras del SDK en `AmiSSL/Developer/include` (`AMISSL_INC`).
- Compilación con `-DAMISSL_NO_STATIC_FUNCTIONS`. No se enlaza `libamisslstubs.a`.
