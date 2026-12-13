# Arquitectura de Moonlight-Amiga

Versión del documento: 0.1.4 (16.11.2026)

Cómo se reparte el trabajo entre piezas y por qué. Los requisitos están en
[ESPECIFICACION.md](ESPECIFICACION.md); las funciones exactas de cada pieza,
en [INTERFACES.md](INTERFACES.md).

En la 0.1 nada de esto está implementado: es el plano. Lo que ya existe son
las cabeceras de `include/moonlight/` y las tablas de `sfd/`.

---

## 1. Las piezas

```
+----------------------------------------------------------------------+
|                              Moonlight                               |   el programa
|  argumentos, PREFERENCIAS (leer, comprobar, guardar), sesión,        |
|  elección de plugins, bucle principal                                |
+------+-------------+-------------+-------------+-------------+------+
       |             |             |             |             |
       v             v             v             v             v
+------------+ +-----------+ +-----------+ +-----------+ +-----------+
| núcleo de  | | plugin de | | plugin de | | plugin(s) | | plugin de |
| protocolo  | | vídeo     | | audio     | | de entrada| | interfaz  |
|(biblioteca)| | *.mlplug | | *.mlplug | | *.mlplug | | *.mlplug   |
+-----+------+ +-----+-----+ +-----+-----+ +-----+-----+ +-----+-----+
      |              |             |             |             |
      v              v             v             v             v
 bsdsocket      videocodec     opusfile      intuition       MUI
 AmiSSL         Picasso96      + AHI         lowlevel        (o ReAction,
                    |          o audio.device                 ClassAct...)
                    v          (Paula)
           videocore.codec (H.264)
           rpivid.codec    (H.265)
```

| Binario | Se instala en | Qué es | Estado |
|---|---|---|---|
| `Moonlight` | el cajón del programa | el cliente: argumentos, preferencias, elección de plugins, sesión | por hacer |
| núcleo de protocolo | `PROGDIR:libs` | moonlight-common-c y la parte de servidor de Moonlight Embedded, como biblioteca | por decidir (D-2) |
| `videocodec.mlplug` | `PROGDIR:Plugins` | vídeo por `videocodec.library` | interfaz definida |
| `ahi.mlplug` | idem | Opus con `opusfile.library`, salida por AHI | interfaz definida |
| `paula.mlplug` | idem | Opus con `opusfile.library`, salida por el audio nativo (`audio.device`) | interfaz definida |
| `intuition.mlplug` | idem | teclado y ratón de la ventana del flujo | interfaz definida |
| `lowlevel.mlplug` | idem | mandos por `lowlevel.library` | interfaz definida |
| `mui.mlplug` | idem | la interfaz gráfica en MUI: editor de preferencias y avisos | interfaz definida |
| otros plugins de interfaz | idem | la misma interfaz en ReAction, ClassAct… | cuando se quieran |

Los programas buscan sus bibliotecas primero en `PROGDIR:libs` y luego en las
rutas habituales del sistema, para poder probar una versión sin instalarla.

## 2. Por qué estas fronteras

**Los plugins son la capa que aísla al programa de las bibliotecas de
terceros.** `videocodec.library` ya es, a su vez, una capa sobre el hardware
(sus decodificadores son ficheros `.codec` en `LIBS:videocodec/`). Aun así el
programa no la llama directamente: llama a un plugin de vídeo. Si mañana
aparece otra biblioteca de decodificación, o hay que decodificar por software,
se escribe otro plugin `.mlplug` y el programa no cambia.

**Decodificar y mostrar van en el mismo plugin.** El VideoCore escribe la
imagen directamente en la memoria de la pantalla. Separar "decodificador" de
"pantalla" obligaría a pasar la imagen por el 68k, que es justo lo que hay que
evitar. Por eso la pantalla la abre el plugin de vídeo y se la presta al
programa.

**Las preferencias son del programa; la interfaz gráfica es un plugin.** No
hay una biblioteca de preferencias aparte: el programa las define, las lee,
las comprueba y las guarda. Cuando el usuario quiere editarlas, el programa
carga un plugin de interfaz y le pasa dos tablas: la *descripción* de cada
preferencia (nombre, tipo, límites, opciones) y una copia de trabajo de los
valores. El plugin crea un control por preferencia, deja que el usuario
cambie los valores y dice con qué botón se cerró. No toca el disco.

De ahí salen los "sabores": un plugin por juego de herramientas gráficas.
Como el plugin se construye recorriendo la tabla, añadir una preferencia no
obliga a tocar ningún sabor, y escribir un sabor nuevo no obliga a tocar el
programa.

**La entrada no usa retrollamadas.** Igual que `videocodec.library`: el
plugin señala a la tarea del programa y el programa recoge los sucesos. Así
el código de un plugin solo corre dentro de las llamadas que se le hacen y no
hay que pensar en qué tarea se ejecuta cada cosa.

## 3. Cómo se eligen los plugins

1. El programa recorre `PROGDIR:Plugins` buscando ficheros `.mlplug`. Es
   una sola extensión y un solo cajón para todas las clases.
2. Abre cada uno con `OpenLibrary()` y le pide su ficha (`GetInfo`), que dice
   de qué clase es.
3. Descarta los que no son plugins o tienen otra generación de la API
   (`ML_API_MAJOR`). El procedimiento completo, paso a paso, está en
   [API_PLUGINS.md](API_PLUGINS.md), apartado 3.
4. Si las preferencias nombran un plugin, usa ese. Si no, el de mayor
   prioridad que sepa hacer lo pedido (hardware por delante de software).

Un plugin que no encuentra su biblioteca de debajo falla al abrirse y queda
descartado sin más: es la forma de que el programa arranque en una máquina a
la que le falta algo y diga qué.

## 4. El camino del vídeo

```
red -> núcleo de protocolo -> Moonlight -> MLV_Submit() -> plugin de vídeo
                                                             |
                                          VC_SendPacket()    v
                                              videocodec.library -> VideoCore
                                                             |
                                    la imagen aparece en la VRAM de la pantalla
                                                             |
                                       el plugin cambia de página (ScrollVPort)
```

- El núcleo entrega cada fotograma como una lista de trozos en formato
  Annex-B. Es lo que `videocodec.library` pide para H.264 y H.265, así que el
  plugin no transforma los datos: los copia a los paquetes de la sesión.
- Moonlight Embedded no pasa marcas de tiempo al decodificador (`mmal.c`):
  cada imagen se muestra en cuanto está. `videocodec.library` tampoco marca el ritmo. El plugin
  muestra la imagen más reciente y descarta las que lleguen tarde.
- A pantalla completa el plugin abre una pantalla de cuatro alturas de imagen
  (tres hasta la 0.1.54), importa sus partes como fotogramas de salida y desplaza la vista a la
  que acaba de llenarse; la parte que se oculta se retiene un refresco antes de
  soltarla. Es el método del ejemplo 2 de `libraries/videocodec.h`.
- Cuando el decodificador pierde la referencia (paquetes perdidos, error de
  flujo), `MLV_Submit()` devuelve `MLERR_NEEDKEYFRAME` y el programa pide un
  fotograma clave al servidor.

## 5. Cómo entra H.265

No hay un camino aparte. Es el mismo plugin y la misma biblioteca:

1. `videocodec.mlplug` pregunta a `videocodec.library` (`VC_QueryCodec()`)
   qué filas de decodificador hay.
2. Si hay una de `VCC_H265` (la pone `rpivid.codec` cuando está instalado),
   el plugin anuncia `MLCODEC_H265` en su `MLV_QueryCodec()`.
3. El programa cruza lo que anuncia el plugin con lo que admite el servidor
   (`serverinfo`) y con la preferencia de códec (`video.codec`). Como el
   plugin se abre antes de negociar, el códec se decide ahí: H.265 solo si
   se pidió y las dos partes lo ofrecen; si no, H.264. El programa ofrece al
   núcleo ese único formato; si el servidor elige otro, la conexión se corta
   con un mensaje (0.3.41).
4. Al abrir, el plugin pide el formato de la pantalla; la biblioteca coloca
   sola el conversor que H.265 necesita.

Mientras no haya decodificador, el paso 2 no ocurre y el programa usa
H.264. El códec activo se muestra en las estadísticas.

## 6. El camino del audio

```
red -> núcleo de protocolo -> Moonlight -> MLA_Play() -> plugin de audio
                                                           |
                               opus_multistream_decode()   v
                                                   opusfile.library
                                                           |
                                              PCM de 16 bits, 48 kHz
                                                           |
                               +---------------------------+----------------+
                               v                                            v
                  ahi.mlplug: tal cual a AHI          paula.mlplug: baja la frecuencia,
                                                       pasa a 8 o 14 bits -> audio.device
```

El protocolo entrega paquetes Opus sin contenedor. `opusfile.library` exporta
el decodificador de libopus tal cual (`opus_multistream_decoder_create()`,
`opus_multistream_decode()`), que es lo que usan los plugins de audio de
Moonlight Embedded. Su salida ya está en el orden de bytes del Amiga.

**Dos salidas, dos plugins.** El usuario elige en las preferencias
(`module.audio`): `ahi` o `paula`.

- `ahi.mlplug` entrega el sonido a AHI sin tocarlo. Por dónde sale lo decide
  el modo de AHI: HDMI con `videocore.audio`, una tarjeta de sonido, o Paula
  a través del propio controlador de AHI.
- `paula.mlplug` no necesita AHI. Pide los canales a `audio.device`, como
  manda el sistema (nada de escribir en los registros de Paula), y adapta el
  sonido a lo que Paula da: menos frecuencia y 8 bits, o 14 bits uniendo dos
  canales por lado.

La parte común (decodificar Opus) es una llamada a `opusfile.library` en cada
plugin, así que no hay código duplicado que mantener. Queda por comprobar si
el decodificador de esa biblioteca acepta decodificar directamente a una
frecuencia menor (24 kHz), que ahorraría CPU y el paso de bajar la frecuencia
en el plugin nativo.

## 7. El camino de la entrada

```
intuition (IDCMP de la ventana del flujo) -> intuition.mlplug --+
lowlevel.library (mandos)                 -> lowlevel.mlplug ---+-> MLI_Poll()
                                                                 |
                                                 Moonlight -> núcleo -> red
```

El plugin traduce el código de tecla de Amiga al código virtual que usa el
protocolo. La combinación para salir la reconoce el plugin y la entrega como
un suceso `MLIT_Quit`.

## 8. Qué viene de Moonlight Embedded

| Origen (`doc/moonlight-embedded-2.7.1`) | Destino | Qué cambia |
|---|---|---|
| moonlight-common-c | núcleo de protocolo | su capa de plataforma (`Platform.c`, `PlatformThreads.h`, `PlatformSockets.c`, `PlatformCrypto.c`): hilos por procesos de DOS y semáforos de Exec, sockets por `bsdsocket.library`, cifrado por AmiSSL. Además, lo que vbcc no trae: ver NOTAS.md, apartado 3 |
| `libgamestream/client.c` | núcleo de protocolo | el emparejamiento usa OpenSSL: pasa a AmiSSL |
| `libgamestream/http.c` | núcleo de protocolo | usa libcurl: se sustituye por un cliente HTTP propio sobre `bsdsocket.library` y AmiSSL |
| `libgamestream/xml.c` | núcleo de protocolo | usa expat: por decidir (D-4) |
| `libgamestream/mkcert.c` | núcleo de protocolo | genera el certificado del cliente con OpenSSL: pasa a AmiSSL |
| `libgamestream/discover.c` | fuera de la serie 0.1 | usa Avahi (mDNS) |
| `libgamestream/sps.c` y `third_party/h264bitstream` | `videocodec.mlplug`, si hace falta | retoca la cabecera SPS para el decodificador de la Pi; hay que comprobar si `videocore.codec` lo necesita |
| `src/main.c`, `src/config.c` | `Moonlight` | `getopt` por `ReadArgs`; fichero de texto por preferencias IFF |
| `src/connection.c` | `Moonlight` | casi igual |
| `src/video/*.c` | `videocodec.mlplug` | se reescribe; `mmal.c` es la referencia, usa el mismo decodificador |
| `src/audio/*.c` | `ahi.mlplug`, `paula.mlplug` | se reescriben; `oss.c` es la referencia más simple |
| `src/input/*.c` | `intuition.mlplug`, `lowlevel.mlplug` | se reescribe; `evdev.c` y `sdl.c` son la referencia |
| `src/loop.c`, `src/platform.c`, `src/sdl.c` | no se usan | los sustituyen el bucle de señales de Exec y la carga de plugins |

## 9. Tareas

Leído ya `Limelight.h` de moonlight-common-c, queda así:

- **El núcleo crea sus propios hilos** para recibir vídeo, audio y control.
  En Amiga serán procesos de DOS creados por su capa de plataforma.
- **El vídeo se recoge, no se recibe por retrollamada.** El núcleo tiene un
  modo pensado para esto (`CAPABILITY_PULL_RENDERER`): en lugar de llamar al
  cliente desde su hilo con cada fotograma, lo deja en una cola y el cliente
  lo pide con `LiWaitForNextVideoFrame()` o `LiPollNextVideoFrame()` y lo
  devuelve con `LiCompleteVideoFrame()`. Así **un único proceso del
  programa** saca el fotograma de la cola y llama a `MLV_Submit()`, que es
  justo lo que piden las reglas: `videocodec.library` quiere que una sesión
  la lleve siempre la misma tarea, y que la abra un Proceso.
- **El audio sí llega por retrollamada** desde el hilo de audio del núcleo
  (`decodeAndPlaySample`). El programa llama desde ahí a `MLA_Play()`; el
  plugin de audio se abre y se usa siempre desde ese mismo hilo o está
  preparado para ello.
  *(Nota de la 0.4.1: lo hecho es otra cosa. La retrollamada copia el
  paquete a una cola y lo toca la tarea del programa
  `Moonlight audio`, que abre, usa y cierra el plugin;
  hasta la 0.4 lo tocaba la tarea principal.)*
- **La tarea principal** de `Moonlight` espera con `Wait()` las señales de
  los plugins de entrada, el aviso de fin de conexión y Ctrl-C, y envía la
  entrada con las funciones `LiSend...()`.
- **El plugin de vídeo** crea además un proceso, una prioridad por debajo,
  que cambia de página, porque `ScrollVPort()` bloquea 19 ms.
- **El plugin de interfaz** corre en la tarea principal, dentro de la llamada
  que lo abre, y solo fuera de un flujo.

El núcleo ofrece dos ayudas más que encajan con esta máquina:

- `CAPABILITY_SLOW_OPUS_DECODER`: el cliente avisa de que decodifica Opus
  despacio y el servidor le manda un audio más ligero. Se activará o no según
  lo que mida el paso E de la hoja de ruta.
- `LiRequestIdrFrame()`: pedir un fotograma clave, para cuando el plugin de
  vídeo devuelve `MLERR_NEEDKEYFRAME`.

### La red: `bsdsocket.library`, sin reescribir nada

Toda la red va por `bsdsocket.library`. No se escribe ninguna pila ni
ninguna función de red propia. Lo único que se hace es **conectar** el
código que ya existe con la biblioteca:

- moonlight-common-c y ENet ya están escritos con la interfaz de sockets BSD
  (`socket`, `bind`, `connect`, `sendto`, `recvfrom`, `setsockopt`,
  `select`). En Amiga esas mismas llamadas son funciones de
  `bsdsocket.library`, con los mismos nombres y argumentos.
- Donde el código usa algo que la biblioteca llama de otra forma, se usa la
  función equivalente **de la biblioteca**: `CloseSocket()` por `close()`,
  `IoctlSocket()` por `ioctl()`, `WaitSelect()` por `select()` y por
  `poll()`, `Errno()` por `errno`.
- ENet separa su parte de sistema en un fichero por plataforma (`unix.c`,
  `win32.c`). El de Amiga es ese mismo fichero con las llamadas dirigidas a
  `bsdsocket.library`.
- Cada proceso que use la red abre la biblioteca para sí, como ella exige.

Si alguna función que el núcleo necesita no está en `bsdsocket.library`
(por ver: `getaddrinfo`, `inet_ntop`), se resuelve con las que sí tiene
(`gethostbyname`, `Inet_NtoA`), no escribiendo una nueva.

## 10. Licencias

Esto no es asesoramiento legal: es lo que dicen los ficheros de licencia de `doc/`.

| Pieza | Licencia | Nota |
|---|---|---|
| Moonlight Embedded, moonlight-common-c | GPL-3.0 | lo que derive de ellos es GPL-3.0 |
| emu68-vchiq-library | BSD-3-Clause | su `AGENTS.md` prohíbe meter código GPL **en ella**; usarla desde fuera no la toca |
| opusfile.library | BSD de 3 cláusulas | |
| MUI | propietaria, biblioteca del sistema | solo la usa `mui.mlplug` |

Los plugins no contienen código de Moonlight, así que su licencia se puede
elegir aparte (D-5).

## 11. Decisiones abiertas

| Id | Decisión | Opciones | Cuándo hace falta |
|---|---|---|---|
| D-1 | Compilador | **decidido el 16.11.2026: vbcc**, desde MSYS2. Queda por ver si moonlight-common-c y las cabeceras de AmiSSL compilan con él; se comprueba al llegar a la etapa 0.2 | cerrada |
| D-2 | Forma del núcleo de protocolo | una biblioteca compartida propia; o código dentro de `Moonlight` | antes de portar moonlight-common-c |
| D-3 | Biblioteca de C | la del compilador, enlazada en cada binario (excepción de RD-01) | con D-1 |
| D-4 | XML de las respuestas del servidor | `expat.library`; o un lector mínimo propio | al portar `libgamestream` |
| D-5 | Licencia de las piezas propias sin código de Moonlight | GPL-3.0 como el resto; u otra más abierta | antes de publicar |
| D-6 | Puerto ARexx en `Moonlight` para que lo maneje cualquier interfaz | sí o no | después del primer flujo |
