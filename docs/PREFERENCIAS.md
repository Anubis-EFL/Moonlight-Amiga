# Preferencias

Versión del documento: 0.1.23 (17.11.2026)

Qué preferencias hay, dónde se guardan y con qué formato. Los identificadores
exactos están en `include/moonlight/prefs.h`.

---

## 1. Dónde se guardan

Como cualquier preferencia de AmigaOS:

| Fichero | Para qué |
|---|---|
| `ENV:Moonlight/Moonlight.prefs` | las que están en uso (botón Usar) |
| `ENVARC:Moonlight/Moonlight.prefs` | las que sobreviven al reinicio (botón Guardar) |
| `ENVARC:Moonlight/keys/` | las claves del emparejamiento, salvo que la preferencia diga otro sitio |

El programa lee `ENV:`. Si no hay fichero, arranca con los valores por
omisión; no es un error.

## 2. Formato del fichero

Un fichero IFF de preferencias, que el programa lee y escribe con
`iffparse.library`:

```
FORM PREF
  PRHD            cabecera estándar de preferencias (struct PrefHeader)
  MLPR            las preferencias de Moonlight
```

El bloque `MLPR` es una sucesión de registros, todos con esta forma, en el
orden de bytes del Amiga:

| Campo | Tamaño | Contenido |
|---|---|---|
| identificador | 4 bytes | `MLPID_*` |
| tipo | 2 bytes | `MLPT_*` |
| longitud | 2 bytes | bytes del valor que sigue |
| valor | *longitud* bytes | un `LONG` para número, lógico y opción; el texto sin cero final para texto |
| relleno | 0 o 1 byte | para que el siguiente registro empiece en dirección par |

Reglas:

- Un lector **ignora los identificadores que no conoce** y sigue con el
  siguiente registro. Así un fichero escrito por una versión nueva se puede
  leer con una antigua.
- Una preferencia que no aparece en el fichero vale su valor por omisión.
- Un identificador publicado no cambia nunca de significado ni de tipo.

## 3. Lista de preferencias

| Nombre | Identificador | Tipo | Por omisión | Límites u opciones |
|---|---|---|---|---|
| `host.address` | `MLPID_HostAddress` | texto | vacío | hasta 255 caracteres |
| `host.port` | `MLPID_HostPort` | número | 47989 | 1 a 65535 |
| `host.app` | `MLPID_App` | texto | `Desktop` | hasta 127 caracteres |
| `video.width` | `MLPID_VideoWidth` | número | **1920** (hasta la 0.1.164, 1280) | 640 a 1920, múltiplo de 32 |
| `video.height` | `MLPID_VideoHeight` | número | **1080** (hasta la 0.1.164, 720) | 360 a 1080, par |
| `video.fps` | `MLPID_VideoFps` | número | **60** (hasta la 0.1.164, 30) | 10 a 120 |
| `video.bitrate` | `MLPID_VideoBitrate` | número | 0 | 0 (automático) o 500 a 150000 kbit/s |
| `video.codec` | `MLPID_VideoCodec` | opción | `auto` | `auto`, `h264`, `h265`. `auto` elige H.265 si el servidor (`serverinfo`, con `MaxLumaPixelsHEVC` mayor que 0) y el plugin de vídeo lo ofrecen y si no H.264, sin avisar (0.4; hasta la 0.3.43 era siempre H.264); `h264` pide siempre H.264; `h265` pide H.265 y, si no se puede, usa H.264 con aviso en la consola, el registro y unos segundos sobre el vídeo (0.3.41, probado en el Amiga) |
| `video.displayid` | `MLPID_VideoDisplayID` | número | -1 | -1 (el que mejor encaje) o un ModeID |
| `video.windowed` | `MLPID_VideoWindowed` | lógico | no | |
| `video.keepaspect` | `MLPID_VideoKeepAspect` | lógico | sí | |
| `video.depth` | `MLPID_VideoDepth` | opción | **`32`** (hasta la 0.1.164, `16`) | `16`, `32`: bits por píxel de la pantalla (0.1.73; con 32 hace falta un plugin de vídeo API 1.6). Número 18 |
| `video.pacing` | `MLPID_VideoPacing` | lógico | **sí** | cola de presentación de una imagen por refresco: reparte las imágenes a un ritmo uniforme a costa de hasta un refresco de espera. **Activada por omisión desde la 0.1.95**; se apaga con `video.pacing = no`. Necesita un plugin de vídeo 1.10 y 4 partes de pantalla. Número 70 |
| `video.lowlatency` | `MLPID_VideoLowLatency` | lógico | **sí** | baja latencia del decodificador: el flujo no lleva B-frames y el plugin no deja que el decodificador retenga fotogramas. Poner a no solo si el servidor usa B-frames o para comparar. Con un plugin de vídeo anterior a la API 1.9 no tiene efecto. Número 19 |
| `misc.quickprefs` | `MLPID_QuickPrefs` | lógico | **sí** | muestra la zona de preferencias rápidas de la ventana principal; página **Varios**. Número 71 |
| `audio.channels` | `MLPID_AudioChannels` | opción | `2` | `2`, `6`, `8` |
| `audio.ahiunit` | `MLPID_AudioAHIMode` | opción | `0` | solo AHI: la **unidad** de AHI (`0` a `3`, la de las preferencias de AHI). Hasta la 0.1.109 se llamaba `audio.ahimode` (nombre engañoso: el plugin siempre la usó como unidad) y aceptaba hasta 2147483647; `audio.ahimode` se sigue entendiendo en la línea de órdenes |
| `audio.ahiswap` | `MLPID_AudioAHISwap` | lógico | no | (0.4.2) solo AHI: intercambia el canal izquierdo y el derecho antes de escribir en AHI. Para equipos donde con AHI se oye al revés (`NOTAS.md`, «canales de audio invertidos con AHI Paula»). No vale para el plugin `paula`. Si además está puesta la variable `AHIpaulaSwapChannels` de AHI, se intercambia dos veces y vuelve a oírse al revés: usar una sola de las dos |
| `audio.playonhost` | `MLPID_AudioPlayOnHost` | lógico | no | |
| `audio.volume` | `MLPID_AudioVolume` | número | 100 | 0 a 100 |
| `audio.outputrate` | `MLPID_AudioOutputRate` | número | 0 | 0 (la mejor de la salida) o 8000 a 48000 Hz |
| `audio.highquality` | `MLPID_AudioHighQuality` | lógico | no | solo audio nativo: 14 bits en lugar de 8 |
| `input.viewonly` | `MLPID_InputViewOnly` | lógico | no | |
| `input.grabmouse` | `MLPID_InputGrabMouse` | lógico | sí | |
| `input.paddead` | `MLPID_InputPadDead` | número | 8 | 0 a 50: % del recorrido de las palancas que se ignora (zona muerta radial con reescalado, 0 = ninguna) |
| `input.padstick` | `MLPID_InputPadStick` | opción | `dpad` | `dpad`, `left`, `both`: a dónde va la dirección de un mando sin palanca analógica |
| `net.packetsize` | `MLPID_NetPacketSize` | número | 1392 | 512 a 1472 |
| `net.remote` | `MLPID_NetRemote` | opción | `auto` | `auto`, `no`, `yes` |
| `net.discover` | `MLPID_NetDiscover` | sí/no | sí | (0.1.121) al abrir la ventana principal busca servidores por mDNS, comprueba el estado de los de la lista y, si el elegido está emparejado, pide sus aplicaciones. El botón **Buscar** funciona siempre. |
| `module.video` | `MLPID_ModuleVideo` | plugin (4b) | `auto` | `auto` o el nombre de un plugin de vídeo; página **Vídeo** |
| `module.audio` | `MLPID_ModuleAudio` | plugin (4b) | **`paula`** (hasta la 0.1.164, `auto`) | `auto`, `off` (sin sonido) o `ahi`, `paula`...; página **Audio** |
| `module.input` | `MLPID_ModuleInput` | plugin (4b) | `auto` | `auto`, `off` (solo ver y oír) o un plugin de teclado y ratón; página **Entrada** |
| `module.pad` | `MLPID_ModulePad` | plugin (4b) | `auto` (0.1.115) | `auto` (todos los de mandos), `off` (sin mandos) o `gip`, `lowlevel`...; página **Entrada** |
| `module.gui` | `MLPID_ModuleGui` | plugin (4b) | `auto` | `auto` o un sabor de interfaz; página **Interfaz** |
| `misc.keydir` | `MLPID_KeyDir` | texto | `ENVARC:Moonlight/keys` | hasta 255 caracteres |
| `misc.quitappafter` | `MLPID_QuitAppAfter` | lógico | no | |
| `misc.optimizegame` | `MLPID_OptimizeGame` | lógico | sí | |
| `misc.verbose` | `MLPID_Verbose` | número | 0 | 0 a 2. Solo controla la consola (Quiet), no el registro |
| `misc.log` | `MLPID_LogLevel` | opción | `off` | (0.3.41) `MLStream.log`: `off` (no se escribe), `events` (eventos y errores) o `all` (todo, con el latido de una línea por segundo). Número 77 |
| `misc.showstats` | `MLPID_ShowStats` | lógico | no | |
| `misc.overlay` | `MLPID_StatsOverlay` | lógico | no | (0.1.227) overlay de estadísticas sobre el vídeo al empezar; en la sesión se cambia con Ctrl+Alt+Mayús+S. |
| `stream.pri.audio` | `MLPID_PriAudio` | número | **4** (hasta la 0.1.293, 3) | (0.1.296) -5 a 10. Prioridad de exec de las tareas de audio de la sesión. |
| `stream.pri.video` | `MLPID_PriVideo` | número | **3** (hasta la 0.1.293, 2) | (0.1.296) -5 a 10. Prioridad de las tareas de vídeo y de red (las que reciben y envían los fotogramas al decodificador) y, desde la 0.4.9, de la tarea `Moonlight video` (hasta la 0.4.8 esa tarea heredaba `stream.pri.main`) |
| `stream.connwarn` | `MLPID_ConnWarn` | lógico | **sí** (1) | (0.3.1) aviso de «mala conexión» durante el stream: línea roja sobre el vídeo, igual en pantalla completa y en ventana (hasta la 0.3.41, con el vídeo en ventana se abría además una ventana de aviso; se quitó en la 0.3.42 porque robaba el foco). Mismo alcance que la opción de avisos de conexión de moonlight-qt: solo apaga el aviso reversible; el aviso de corte (código ≠ 0 o fallo de arranque) no se puede apagar. El umbral lo decide el núcleo (30 % en 3 s, 15 % dos veces seguidas; vuelve a bueno con ≤ 5 %). |
| `stream.pri.main` | `MLPID_PriMain` | número | **3** (hasta la 0.1.293, 2) | (0.1.296; en la 0.1.291 se llamaba `stream.pri.gui`, por omisión 0) -5 a 10. Prioridad de la tarea principal mientras hay sesión: atiende la ventana, la entrada y los mandos (hasta la 0.4.1 también entregaba los fotogramas a `videocodec` y llevaba los pulsos; desde la 0.4.2 lo hace la tarea `Moonlight video`, con `stream.pri.video` desde la 0.4.9; con `ML_VIDEOTASK 0`, la principal como antes). Al terminar vuelve a la que tenía |
| `misc.artdir` | `MLPID_ArtDir` | texto | `ENVARC:Moonlight/Art` | (0.1.122) cajón de las miniaturas de las aplicaciones, un subcajón por servidor. Hasta 255 caracteres |

De dónde salen los valores por omisión:

- **1280x720 a 30 fps** es la primera meta de rendimiento de la
  especificación. Moonlight Embedded usa 60 fps; aquí se empieza por abajo
  hasta medir.
- **Puerto 47989 y paquete de 1392** son los de Moonlight Embedded
  (`src/config.c`).
- **Los límites de ancho y alto** son los de `videocore.codec`. Si un plugin
  de vídeo admite más, hay que revisar esta tabla: los límites reales los da
  el plugin y la biblioteca de preferencias solo impide lo que ningún plugin
  conocido acepta.

Los límites de la tabla se cumplen al cambiar cada valor
(`MLP_SetNumber()`), y por eso un valor fuera de límites nunca llega a
guardarse. Hay además **reglas que cruzan varias preferencias**, que se
comprueban con `MLP_Check()` antes de usar o guardar:

| Regla | Para qué |
|---|---|
| `video.width` múltiplo de 32 | lo exige el decodificador |
| `video.height` par | idem |
| `video.bitrate` es 0 o al menos 500 | por debajo no hay vídeo útil |
| `audio.outputrate` es 0 o al menos 8000 | por debajo Paula/AHI no lo admiten |

Estado: tabla y reglas **implementadas en la 0.1.6** (`src/prefs_table.c` y
`src/prefs.c`) y probadas en el PC. Lo que cambiaría si un plugin de vídeo
admitiera más (por ejemplo más de 1920x1080) se revisa en esta tabla.

## 3b. Cómo se leen los valores

El orden de prioridad, de menor a mayor: **valor por omisión → fichero de
`ENV:` → línea de órdenes** y tipos de herramienta del icono (0.1.256).
Un valor del fichero que esta versión no conoce, que tiene otro tipo o que
está fuera de límites **se ignora y se cuenta**; el programa lo avisa y
devuelve 5, pero arranca. Un fichero cortado a medias aplica lo que había
antes del corte y también avisa.

## 4. Quién hace qué

Las preferencias son del programa. No hay biblioteca de preferencias.

| Tarea | Quién |
|---|---|
| Definir la tabla de preferencias (este documento, `prefs.h`) | el programa |
| Leer y escribir el fichero IFF | el programa |
| Comprobar límites y reglas cruzadas | el programa |
| Aplicar lo que venga en la línea de órdenes o en los tipos de herramienta por encima del fichero | el programa |
| Dibujar los controles y recoger lo que el usuario cambia | el plugin de interfaz (`.mlplug`) |
| Poner los textos visibles, traducidos, usando `Name` como clave | el plugin de interfaz, con su catálogo |

El programa le pasa al plugin un `struct MLPrefSet`: la tabla de
descripciones y una copia de trabajo de los valores. El plugin devuelve con
qué botón se cerró la ventana. El detalle está en
[INTERFACES.md](INTERFACES.md), apartado 5.

Para las preferencias `module.*` el programa rellena `Suggestions` con los
plugins que ha encontrado en disco, de modo que el editor ofrece, por
ejemplo, `ahi` y `paula` para el audio y `mui` para la interfaz.

## 4b. Elegir un plugin (0.1.110, API 1.14)

**Problema:** hasta la 0.1.109 los cinco `module.*` eran cajas de texto vacías, y «vacío» significaba «automático» sin decirlo; no se veía qué plugins hay ni cuál se usa, y un
plugin nuevo no aparecía en ningún sitio.

**Valores (los mismos en el fichero, en la línea de órdenes y en la interfaz):**

| Valor | Significa | Dónde vale |
|---|---|---|
| `auto` | el de mayor prioridad de **su clase** que se pueda abrir; en un empate, el de nombre menor en orden alfabético (ya no decide el orden del disco) | todas |
| `off` (alias `none`) | no usar ninguno: sin sonido, sin teclado ni ratón, sin mandos | `module.audio`, `module.input`, `module.pad` |
| un nombre | exactamente ese plugin; si no está, el programa lo dice y no elige otro | todas |

Los nombres `auto`, `off` y `none` están **reservados**: ningún plugin puede llamarse así. Por omisión todas valen `auto` (0.1.115: también `module.pad`; en los mandos `auto` abre **todos** los plugins). **Un valor vacío ya no existe:** un fichero guardado con una versión anterior que traiga un texto vacío se lee como el valor por omisión de esa preferencia (`auto`, también en
`module.pad` desde la 0.1.115; hasta la 0.1.114 era `off`).

**El programa descubre los plugins.** Antes de abrir el editor recorre `PROGDIR:Plugins`, lee la ficha de cada uno (`MLPlugInfo`: nombre, clase, prioridad) y rellena `Suggestions`
de cada preferencia `module.*` con los de **su clase** (vídeo, audio, entrada, mandos, interfaz). Un plugin nuevo aparece solo, sin tocar la tabla. `PLG_List(clase, nombres, máx)` en
`src/plugin.c`; las listas viven en la copia de trabajo (`MLP_SetPluginNames` en `prefs.c`), no en la tabla constante.

**Cambios en `MLPrefDesc` (al final de la estructura; `Size` y `DescSize` ya cubren el crecimiento):**
- `ULONG Flags`: `MLPF_PluginList` (1): el valor se elige de una lista cerrada, no se escribe; `MLPF_AllowOff` (2): la lista incluye «Ninguno» (`off`).
- `ULONG PluginKind`: `MLMK_*` de la clase que se lista.
Un plugin de interfaz que no conozca estos campos (o un programa antiguo que no los traiga: `d->Size` más corto) trata la preferencia como un texto normal.

**Cómo se ve en la interfaz `mui` (un selector cíclico por clase, no una caja de texto):**
- `Automatico (el de mayor prioridad)` y, si `MLPF_AllowOff`, `Ninguno`; después cada plugin encontrado, por su nombre.
- Si el valor guardado ya no está instalado, sigue saliendo como última opción con `(no encontrado)` y se conserva si el usuario no lo cambia.
- Cada selector va en la página del tema, no en una página aparte de «Plugins»: `module.video` en **Vídeo**, `module.audio` en **Audio**, `module.input` y `module.pad` en **Entrada**.
  La página «Plugins» pasa a llamarse **Interfaz** y solo trae `module.gui`.

**Línea de órdenes:** `SET module.input=auto`, `PAD=off`, `AUDIO=paula`... sin cambios de sintaxis; `auto`, `off` y `none` se aceptan en cualquiera (en las que no admiten `off`, se rechaza
con el mensaje habitual de valor no válido). La línea de órdenes y el fichero siguen aceptando el nombre de un plugin que no está instalado (útil en otro equipo); solo la interfaz lo
limita a lo encontrado.

## 5. El sonido: AHI o nativo

`module.audio` decide por dónde sale el sonido:

| Valor | Plugin | Salida |
|---|---|---|
| `ahi` | `ahi.mlplug` | AHI, en la unidad de `audio.ahiunit` (0 a 3; las unidades se definen en las preferencias de AHI) |
| `paula` | `paula.mlplug` | el audio nativo del Amiga, por `audio.device` |
| `auto` | el de mayor prioridad que se pueda abrir | AHI si está instalado; si no, el nativo |
| `off` | ninguno | sin sonido (solo se cuentan los paquetes) |

En la interfaz, la página **Audio** trae primero este selector (Automatico / Ninguno / `ahi` / `paula`) y después `audio.ahiunit`, que solo cuenta con `ahi` (con `paula` no
hace nada). Elegir el *modo de audio* concreto de AHI no se puede con la interfaz de dispositivo que usa `ahi.mlplug` (`INTERFACES.md`, `MLAA_AHIMode`); si se quisiera, haría falta
`ahi.library`, y queda como idea aparte.

`audio.outputrate` y `audio.highquality` afinan la salida. Con AHI lo normal
es dejarlos como están. Con el audio nativo, `audio.highquality` elige entre
8 bits y 14 bits, y `audio.outputrate` la frecuencia; con 0 el plugin elige
la más alta que Paula dé con el modo de pantalla en uso.
