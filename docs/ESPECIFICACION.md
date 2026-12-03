# Especificación de Moonlight-Amiga

Versión del documento: 0.1.1 (16.11.2026)

Este documento dice **qué** tiene que hacer el programa y con qué límites.
El **cómo** está en [ARQUITECTURA.md](ARQUITECTURA.md) y los contratos entre
piezas en [INTERFACES.md](INTERFACES.md).

---

## 1. Objeto

Un cliente de Moonlight para AmigaOS 3.x: el Amiga se conecta a un PC que
ejecuta Sunshine (o NVIDIA GameStream), recibe su imagen y su sonido en
directo y le devuelve teclado, ratón y mandos.

Parte de Moonlight Embedded 2.7.1 y de su núcleo de protocolo,
moonlight-common-c. La decodificación de vídeo la hace el VideoCore de la
Raspberry Pi a través de `videocodec.library`; el 68k se ocupa de la red, del
protocolo, del audio y de la entrada.

## 2. Máquina objetivo

| Elemento | Requisito | De dónde sale |
|---|---|---|
| Acelerador | PiStorm32 con PI4/CM4 (BCM2711) | objetivo del proyecto |
| Emulación | Emu68 posterior a 1.1.0-beta.1, con `dtoverlay=cma` en `config.txt` | README de emu68-vchiq-library |
| Sistema | AmigaOS 3.x; se prueba en 3.2 | |
| Gráficos | Picasso96 con pantalla RTG | README de emu68-vchiq-library |
| Vídeo | `videocodec.library` con `videocore.codec` (H.264); `rpivid.codec` para H.265 | idem |
| Audio | `opusfile.library` 1.0 del CPU instalado; para la salida, AHI 4 o 6 **o** el audio nativo del Amiga (`audio.device`) | opusfile.readme |
| Red | pila TCP/IP con `bsdsocket.library` (Roadshow u otra) | |
| Cifrado | AmiSSL | necesario para emparejar y para HTTPS |

La máquina de referencia va a 2,2 GHz. Ningún número de rendimiento de este
documento está medido en ella todavía: son los de la documentación de cada
biblioteca.

## 3. Requisitos funcionales

Cada requisito tiene un identificador para citarlo en el changelog y en las
pruebas.

| Id | Requisito |
|---|---|
| RF-01 | Emparejar el Amiga con un servidor mediante PIN, y deshacer el emparejamiento. |
| RF-02 | Listar las aplicaciones que ofrece un servidor emparejado. |
| RF-03 | Iniciar el flujo de una aplicación y mostrarlo a pantalla completa en una pantalla RTG. |
| RF-04 | Mostrarlo también en una ventana de una pantalla pública (más lento: lleva una copia por fotograma). |
| RF-05 | Reproducir el sonido del flujo en estéreo, por AHI o por el audio nativo del Amiga (Paula), a elección del usuario. |
| RF-06 | Enviar teclado y ratón al servidor. |
| RF-07 | Enviar mandos de juego al servidor. |
| RF-08 | Salir del flujo con una combinación de teclas y dejar el Amiga como estaba. |
| RF-09 | Cerrar en el servidor la aplicación en curso, a petición. |
| RF-10 | Guardar y leer preferencias; cada una con un valor por omisión razonable. |
| RF-11 | Funcionar desde el Shell (plantilla `ReadArgs`) y desde Workbench (tipos de herramienta). |
| RF-12 | Ofrecer una interfaz gráfica para editar las preferencias. El primer sabor es MUI. |
| RF-13 | Informar al salir de lo que pasó: fotogramas mostrados y descartados, errores de audio. |
| RF-14 | Decir con claridad qué falta cuando no puede arrancar (biblioteca, modo de pantalla, memoria de vídeo). |

Fuera del alcance de la serie 0.1: descubrimiento automático de servidores
(mDNS), sonido 5.1 y 7.1, HDR, AV1, micrófono, tacto, y el mapeo de mandos por
fichero de Moonlight Embedded.

## 4. Requisitos de diseño

Son las reglas que el usuario ha fijado para el proyecto. Mandan sobre
cualquier atajo de implementación.

| Id | Requisito |
|---|---|
| RD-01 | **Bibliotecas compartidas, nada enlazado estáticamente.** Todo lo que sea una biblioteca funcional (códec de audio, decodificador de vídeo, cifrado, interfaz gráfica, las piezas propias del proyecto) se abre con `OpenLibrary()`. Única excepción: el arranque y la biblioteca de C del compilador, que en AmigaOS 68k van dentro de cada binario. |
| RD-02 | **Diseño modular.** Vídeo, audio y entrada son plugins cargados en tiempo de ejecución. Cambiar de decodificador o de salida de audio es instalar otro plugin, sin recompilar el programa. |
| RD-03 | **La interfaz gráfica no forma parte del programa: es un plugin con sabores.** El programa define, lee y guarda las preferencias él mismo (no hay biblioteca de preferencias aparte) y carga un plugin de interfaz (`mui.mlplug` el primero) para que el usuario las edite. Otro sabor (ReAction, ClassAct…) es otro plugin, sin tocar el programa. |
| RD-04 | **H.265 por elección.** El programa no lleva escrito un códec: pide el que elige `video.codec` si el servidor lo ofrece y el plugin de vídeo lo anuncia (`QueryCodec`) a ese tamaño; si no, usa H.264 y avisa. `auto` elige H.265 si el servidor y el plugin lo ofrecen y si no H.264 (0.4); con `h265` forzado, si no se puede, el aviso sale también sobre el vídeo. Desde la 0.3.41; probado en el Amiga (pantalla completa y ventana). |
| RD-05 | **Filosofía de Amiga.** Se usan las funciones del sistema para lo que el sistema ya hace: `ReadArgs`, tipos de herramienta, `ENV:`/`ENVARC:`, IFF para las preferencias, AHI, Picasso96, señales y puertos de mensajes. Nada de saltarse al sistema. |
| RD-06 | **Código legible por una persona.** Nombres claros, funciones cortas, un comentario al principio de cada fichero que diga qué hace, y un comentario por función. |
| RD-07 | **Todo documentado.** Cada pieza tiene su especificación antes de escribirse; cada decisión queda anotada con su motivo. |
| RD-08 | **Versiones pequeñas.** Cada cambio es una versión nueva (0.1, 0.1.1, 0.1.2…) con su entrada en el changelog. Ver [VERSIONADO.md](VERSIONADO.md). |
| RD-09 | **Se siguen las indicaciones de los `.md` de cada carpeta de terceros** cuando se usa o se toca su contenido. |
| RD-10 | **La API de plugins es estable e independiente de la versión del programa.** Una extensión (`.mlplug`), un cajón (`PROGDIR:Plugins`), la misma tabla común en las cuatro clases; lo publicado nunca cambia, solo se añade. | lo pidió el usuario: la API tiene que ser coherente y no cambiar con cada versión; ver [API_PLUGINS.md](API_PLUGINS.md) |

## 5. Límites conocidos

Vienen de la documentación de las bibliotecas que hay en `doc/`. El programa
debe respetarlos al negociar con el servidor, porque el firmware del
VideoCore no avisa cuando se los pasan: da imágenes malas o ninguna.

### 5.1 Vídeo H.264 (`videocore.codec`)

| Límite | Valor | Consecuencia para Moonlight |
|---|---|---|
| Formato | Annex-B, 8 bits, 4:2:0, perfil Baseline, Main o High | nunca pedir HDR ni 4:4:4 con H.264 |
| Tamaño | 2032 píxeles de ancho y 8192 macrobloques como máximo | tope en 1920x1080 |
| Ritmo | 1080p a 60 fps con 64 Mbit/s se decodifica a 67 fps | la decodificación no es el cuello de botella |
| Filas | grupos enteros de 32 píxeles, altura par | 1920, 1280, 1024, 800 y 640 valen; 1366 no |
| Formatos de pantalla | RGB16 (R5G6B5PC), RGB24, BGR24, BGRA32, RGBA32; nunca ARGB | la pantalla se abre en uno de estos |
| Memoria RTG | 1080p a pantalla completa pide 32 MiB (`dtoverlay=videocore,mem=32`) | con menos, unos 17 fps |
| Memoria del VPU | un 1080p cabe en el `gpu_mem` por omisión; más de 10 fotogramas de referencia piden `gpu_mem=128` | avisar si la apertura da falta de memoria del dispositivo |
| Cambio de pantalla | `ScrollVPort()` cuesta 19 ms por cambio | el cambio de página va en un proceso auxiliar |
| Ventana | una copia del 68k de hasta 8 MB por fotograma a 1080p | la ventana es el modo lento |

### 5.2 Vídeo H.265

Desde la 0.3.41 `video.codec=h265` pide H.265 de verdad y funciona en el Amiga (probado en pantalla completa y en ventana; en pantalla completa, 1080p60 a 20000 kbps, sin fotogramas perdidos). Hace falta `rpivid.codec` instalado y un servidor que ofrezca HEVC; si falta algo, se usa H.264 y se avisa. Las estadísticas muestran el códec activo.

`videocodec.library` 0.5 ya define `VCC_H265` y coloca sola un conversor
detrás del decodificador para dar el formato de la pantalla. El decodificador
es `rpivid.codec`, que usa el bloque HEVC del PI4/CM4 y **no está en la carpeta
`doc/`**: viene en emu68-driver-stack. Sus límites están en su propio README,
que hay que leer antes de activar H.265. El formato de 10 bits está definido
en la cabecera pero el conversor del VideoCore lo rechaza, así que HDR queda
fuera.

### 5.3 Audio

| Límite | Valor |
|---|---|
| Salida de `opusfile.library` | siempre 48 kHz, 16 bits con signo, big endian |
| CPU | una biblioteca por CPU; la de 68040 no debe usarse en un 68060 |
| Velocidad medida por su autor (68080, compilación 68040) | estéreo CELT 128 kbit/s: 1,60 veces tiempo real; 5.1 a 256 kbit/s: 0,53 veces |
| Velocidad sobre Emu68 | sin medir |
| Latencia de `videocore.audio` (salida de AHI por HDMI) | unos 40 ms |

El audio nativo tiene además los límites de Paula, que son del hardware del
Amiga y están **por comprobar en la máquina**: cuatro canales de 8 bits (dos
por lado), una frecuencia máxima en torno a 28 kHz con los modos de pantalla
normales, y 14 bits si se unen dos canales por lado. El sonido de 48 kHz y
16 bits del flujo hay que bajarlo de frecuencia y de resolución. Sale por
los conectores de audio del Amiga, no por HDMI.

### 5.4 Fiabilidad

Si el VideoCore deja de responder solo se recupera con Ctrl-Amiga-Amiga, que
reinicia la Pi. El programa debe detectar el error de enlace, cerrar lo suyo
con orden y decirlo; no puede arreglarlo.

## 6. Objetivos de rendimiento

Son metas, no promesas. Se sustituyen por medidas en cuanto las haya.

| Meta | Valor | Estado |
|---|---|---|
| Primera | 1280x720 a 30 fps con sonido estéreo y entrada | sin medir |
| Segunda | 1280x720 a 60 fps | sin medir |
| Tercera | 1920x1080 a 30 fps | sin medir |
| Aspiración | 1920x1080 a 60 fps | sin medir |

El valor por omisión de las preferencias es la primera meta.

## 7. Criterios de aceptación

Una versión que añade una pieza no se da por buena hasta que:

1. compila sin avisos con el compilador elegido;
2. su programa de prueba corre en la máquina de referencia y el usuario lo confirma;
3. lo medido queda anotado con la fecha;
4. la documentación de esa pieza dice lo que la pieza hace de verdad.
