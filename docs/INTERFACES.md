# Interfaces entre las piezas

Versión del documento: 0.1.5 (16.11.2026) — **API de plugins 1.0**

Aquí está cada función que un plugin ofrece al programa, clase por clase. Lo
que es común a todas las clases —cómo se carga un plugin, la ficha, la tabla
de funciones, las cinco funciones comunes, las reglas de estabilidad— está en
**[API_PLUGINS.md](API_PLUGINS.md)**, que es el documento que manda. Las
estructuras y etiquetas están en `include/moonlight/`; las tablas con sus
registros, en `sfd/`. Si este documento y una cabecera se contradicen, manda
la cabecera y hay que corregir el documento.

---

## 1. Reglas comunes (resumen)

El detalle y el porqué, en API_PLUGINS.md. Aquí lo que hay que tener presente
al leer las clases:

1. **Todo plugin es una biblioteca compartida** `PROGDIR:Plugins/<nombre>.mlplug`,
   abierta con `OpenLibrary()`. Las cuatro clases comparten extensión.
2. **Las posiciones 1 a 5 de la tabla son las mismas en todas las clases**:
   `GetInfo`, `OpenTagList`, `Close`, `GetAttr`, `SetAttrsTagList`. Se describen
   una sola vez, en el apartado 6 de API_PLUGINS.md; en las secciones de cada
   clase solo se dice **qué significan para esa clase** (qué etiquetas admite
   `Open`, qué atributos da `GetAttr`…). Las posiciones 6 a 16 están
   reservadas. Las funciones de cada clase empiezan en la 17.
3. **0 es correcto; los errores son negativos** (`MLERR_*`). Las funciones que
   devuelven un puntero devuelven `NULL` al fallar y dejan el error en
   `MLPA_ErrorPtr` (que cada clase nombra con su prefijo: `MLVA_ErrorPtr`…).
4. **Las estructuras que cruzan la API empiezan por `Size`.** Quien llama pone
   `Size` a su `sizeof`; quien lee comprueba con `ML_HAS_FIELD()`.
5. **Lo publicado no cambia.** Solo se añade por el final (API_PLUGINS.md,
   apartado 4).
6. **Sin retrollamadas.** El código del plugin solo corre dentro de las
   llamadas que se le hacen. Cuando tiene algo que entregar, señala a una
   tarea y esta lo recoge.
7. **Los punteros que se pasan a una función solo valen durante la llamada**,
   salvo que la función diga otra cosa. Lo que el plugin necesite después, lo
   copia.
8. **Un plugin de cada clase a la vez por programa**, salvo los de entrada,
   que pueden ser varios. El programa lleva una base de biblioteca por clase
   cargada (`MLVideoBase`, `MLAudioBase`, `MLInputBase`, `MLGuiBase`).
9. **Un atributo o una etiqueta desconocidos no son un error de uso**:
   `GetAttr` responde `MLERR_UNSUPPORTED`; `Open` y `SetAttrs` ignoran las
   etiquetas que no conocen.

---

## 2. Plugin de vídeo — `<nombre>.mlplug`

Cabecera: `moonlight/video_plugin.h`. Tabla: `sfd/mlvideo.sfd`.

Posiciones de la tabla: 1 a 5, las comunes (`GetInfo`, `OpenTagList`, `Close`,
`GetAttr`, `SetAttrsTagList`); 6 a 16 reservadas; **17 `QueryCodec`, 18
`Submit`, 19 `GetStats`**.

### `LONG MLV_GetInfo(struct MLPlugInfo *info)`

Rellena la ficha del plugin: versión de interfaz, clase (`MLMK_Video`),
nombre corto, descripción y prioridad.

- `info`: con `Size` ya puesto.
- Devuelve: `ML_OK`, o `MLERR_BADPARAM` si `info` es `NULL` o `Size` no llega
  ni al campo `Kind`.

No abre hardware. Tiene que poder llamarse en una máquina sin el
decodificador instalado.

### `LONG MLV_QueryCodec(ULONG index, struct MLVideoCodecCaps *caps)`

Enumera lo que el plugin decodifica **en esta máquina, ahora**. Se llama con
`index` 0, 1, 2… hasta que falla.

- Devuelve: `ML_OK` y la fila rellena; `MLERR_BADPARAM` cuando no hay más
  filas; `MLERR_NODEVICE` si falta la biblioteca de debajo.

El plugin pregunta a su biblioteca en cada llamada, no lleva una lista fija.
Así el códec H.265 aparece en cuanto se instala su decodificador (la sesión lo usa solo si `video.codec=h265`).

### `struct MLVideo *MLV_OpenTagList(struct TagItem *tags)`

Abre la pantalla o la ventana y el decodificador para un flujo.

- Etiquetas obligatorias: `MLVA_Codec`, `MLVA_Width`, `MLVA_Height`.
- Opcionales: `MLVA_Fps`, `MLVA_DisplayID`, `MLVA_Windowed`,
  `MLVA_PubScreen`, `MLVA_KeepAspect`, `MLVA_Depth` (desde 1.6: 16 o 32 bits
  por píxel, por omisión 16), `MLVA_LowLatency` (desde 1.9: el flujo no lleva
  B-frames, el plugin reduce la cola del decodificador; por omisión no; un
  plugin anterior la ignora), `MLVA_ErrorPtr`.
- Devuelve: el flujo abierto, o `NULL`. Errores en `MLVA_ErrorPtr`:
  `MLERR_UNSUPPORTED` (códec o tamaño fuera de lo que da `MLV_QueryCodec()`),
  `MLERR_NODEVICE` (no hay modo de pantalla que valga, o falta el hardware),
  `MLERR_NOMEM`.

Si falla no deja nada abierto.

### `VOID MLV_Close(struct MLVideo *video)`

Cierra el decodificador y después la pantalla, en ese orden. Admite `NULL`.
Después de esta llamada los punteros que dio `MLV_GetAttr()` no valen: el
programa cierra antes sus plugins de entrada.

> Comportamiento de `videocodec.mlplug` (probado desde la 0.1.9): `MLV_Submit` con
> `Buffers == NULL` solo atiende al decodificador (vacía lo pendiente);
> `MLV_Submit` con `FrameType == MLVFT_Flush` (API 1.1) avisa del fin del
> flujo: se manda al decodificador un paquete vacío con la marca de fin y se
> siguen atendiendo las imágenes que salgan;
> `MLVA_Windowed` da `MLERR_UNSUPPORTED`; abrir, enviar y cerrar deben
> hacerse desde la misma tarea.

### `LONG MLV_Submit(struct MLVideo *video, struct MLVideoUnit *unit)`

Entrega un fotograma comprimido, o (`FrameType == MLVFT_Flush`, API 1.1) avisa de que no vendrán más para que el decodificador saque las últimas imágenes que retiene. Puede llamarse desde una tarea distinta de
la que abrió el flujo, pero siempre desde la misma.

- Devuelve: `ML_OK`; `MLERR_NEEDKEYFRAME` si el plugin ha perdido la
  referencia y el programa debe pedir un fotograma clave; `MLERR_STREAM` si
  el flujo no es decodificable (perfil o tamaño no admitidos);
  `MLERR_TRANSPORT` si el hardware ha dejado de responder, y entonces solo
  queda `MLV_Close()`.

No bloquea más de lo que tarde en copiar los datos. Si el decodificador no
tiene sitio, el plugin descarta y devuelve `MLERR_NEEDKEYFRAME`.

### `LONG MLV_GetAttr(struct MLVideo *video, ULONG attr, ULONG *storage)`  — posición 4

Lee un atributo del flujo abierto: `MLVA_Window`, `MLVA_Screen` y, desde la 1.4, `MLVA_SigMask` (la máscara de la señal del plugin, para que el programa la espere con `Wait()` junto con las suyas; 0 si no usa ninguna).

- Devuelve: `ML_OK`, o `MLERR_UNSUPPORTED` si el atributo no existe.

### `LONG MLV_SetAttrsTagList(struct MLVideo *video, struct TagItem *tags)`  — posición 5

En la API 1.0 el plugin de vídeo no tiene atributos que cambiar con el flujo
abierto: devuelve `MLERR_UNSUPPORTED`. Existe para que la tabla sea la de
todas las clases.

### `LONG MLV_Service(struct MLVideo *video, ULONG *nextMs)`  — posición 20 (desde la API 1.4)

Atiende al plugin sin entregarle datos: recoge lo que el decodificador haya terminado y lo muestra al momento, sin retener nada. En
`*nextMs` devuelve cuántos milisegundos faltan para que el plugin tenga algo que hacer (soltar una parte retenida; 0 = nada
pendiente: basta esperar la señal `MLVA_SigMask` o la siguiente entrega). El programa la llama cuando salta esa señal o vence ese
plazo. Desde la misma tarea que abrió el flujo. No bloquea.

- Devuelve: `ML_OK`, o los mismos errores graves que `MLV_Submit` (`MLERR_STREAM`, `MLERR_TRANSPORT`); `MLERR_BADSTATE` si el flujo no está abierto.
- Un plugin anterior a la 1.4 no tiene esta posición: el programa comprueba `ApiMinor >= 4` antes de llamarla.

### `LONG MLV_GetStats(struct MLVideo *video, struct MLVideoStats *stats)`

Copia los contadores. Barata: se puede llamar una vez por segundo.

Desde la API 1.7 la estructura trae además tiempos de decodificación y de presentación (`DecodeCount`, `DecodeSumUs`, `DecodeMaxUs`, `PresentSumUs`, `PresentMaxUs`). Se copia hasta el `Size` pedido: quien llama pone a cero la estructura antes y comprueba `ApiMinor >= 7`. Desde la API 1.8, además, `InflightSum` e `InflightMax` (fotogramas dentro del decodificador al salir cada imagen; comprobar `ApiMinor >= 8`).

---

## 3. Plugin de audio — `<nombre>.mlplug`

Cabecera: `moonlight/audio_plugin.h`. Tabla: `sfd/mlaudio.sfd`.

Posiciones: 1 a 5 comunes; 6 a 16 reservadas; **17 `GetCaps`, 18 `Play`, 19
`GetStats`**. (`GetAttr` no define atributos en la 1.0 y devuelve
`MLERR_UNSUPPORTED`.)

### `LONG MLA_GetInfo(struct MLPlugInfo *info)`

Como `MLV_GetInfo()`, con clase `MLMK_Audio`.

> Comportamiento de `ahi.mlplug` y `paula.mlplug` (0.1.11, sin probar): los dos
> comparten decodificación (`opusfile.library`, decodificador multicanal) y
> solo aceptan **mono o estéreo** (`MaxChannels = 2`; `MLAA_Channels` mayor da
> `MLERR_UNSUPPORTED`: AHI por dispositivo y Paula no tienen 5.1). Juntan los
> paquetes en bloques de unos 20 ms y mantienen cuatro en cola; si no queda
> ninguno libre **tiran** el paquete (`PacketsDropped`). Un paquete de longitud
> 0 se trata como pérdida y el decodificador la disimula. Abrir, enviar y
> cerrar, desde la misma tarea.
>
> `ahi.mlplug`: usa la **interfaz de dispositivo** de AHI (`CMD_WRITE`,
> 16 bits estéreo a 48000 Hz, peticiones encadenadas con `ahir_Link`).
> `MLAA_AHIMode` se toma como la **unidad** de AHI (0 a 3; fuera de ese rango, 0);
> el modo de audio concreto lo decide AHI por sus preferencias.
>
> `paula.mlplug`: remuestrea 48000 Hz a la frecuencia pedida con
> `MLAA_OutputRate` (hasta 28603 Hz en PAL; 0 = la mayor) por interpolación
> lineal, 8 bits por canal, o 14 bits con `MLAA_HighQuality` (cuatro canales
> de Paula: el fuerte con los 8 bits altos, el débil, a volumen 1, con los 6
> bajos). Arranca los canales a la vez con `CMD_STOP`/`CMD_START`. Si otro
> programa tiene los canales de Paula, `MLA_OpenTagList` da `MLERR_NODEVICE`.

### `LONG MLA_GetCaps(struct MLAudioCaps *caps)`

Dice cuántos canales admite el plugin en esta máquina, y la frecuencia y la
resolución de su salida (48000 Hz y 16 bits por AHI; menos por el audio
nativo, que además marca `MLACF_Resamples`).

- Devuelve: `ML_OK`, o `MLERR_NODEVICE` si falta el decodificador o la
  salida de audio.

### `struct MLAudio *MLA_OpenTagList(struct TagItem *tags)`

Abre el decodificador y la salida para un flujo.

- Etiquetas obligatorias: `MLAA_SampleRate`, `MLAA_Channels`, `MLAA_Streams`,
  `MLAA_CoupledStreams`, `MLAA_Mapping`, `MLAA_SamplesPerFrame`. Son los
  valores que el protocolo da al empezar el flujo.
- Opcionales: `MLAA_AHIMode` (solo plugins de AHI), `MLAA_OutputRate`,
  `MLAA_HighQuality` (solo audio nativo), `MLAA_SwapChannels` (solo plugins de
  AHI, API 1.32), `MLAA_ErrorPtr`. Un plugin ignora
  las etiquetas que no son para él.
- Devuelve: el flujo abierto, o `NULL`. `MLERR_NODEVICE` si la salida no
  está disponible: no hay AHI, o los canales de Paula los tiene otro programa.

El flujo siempre se describe a 48000 Hz. Si la salida no llega a esa
frecuencia, bajar la frecuencia es trabajo del plugin.

### `VOID MLA_Close(struct MLAudio *audio)`

Para la reproducción, espera a que la salida devuelva sus bloques y cierra.
Admite `NULL`.

### `LONG MLA_Play(struct MLAudio *audio, UBYTE *data, LONG length)`

Decodifica un paquete y lo pone en cola para reproducirse.

- `data`, `length`: un paquete Opus tal como llega. `length` 0 significa
  paquete perdido: el decodificador rellena el hueco.
- Devuelve: `ML_OK`; `MLERR_STREAM` si el decodificador rechaza el paquete
  (se cuenta y se sigue); `MLERR_NODEVICE` si la salida ha fallado.

Si la cola de salida va con retraso, el plugin descarta el paquete en lugar
de acumular latencia.

### `LONG MLA_SetAttrsTagList(struct MLAudio *audio, struct TagItem *tags)`  — posición 5

Cambia el volumen (`MLAA_Volume`) con el flujo en marcha.

### `LONG MLA_GetStats(struct MLAudio *audio, struct MLAudioStats *stats)`

Copia los contadores, entre ellos el tiempo medio de decodificar un paquete.
Es la medida que dice si el 68k llega a tiempo real.

---

## 4. Plugin de entrada — `<nombre>.mlplug`

Cabecera: `moonlight/input_plugin.h`. Tabla: `sfd/mlinput.sfd`.

Posiciones: 1 a 5 comunes; 6 a 16 reservadas; **17 `Poll`, 18 `Rumble`**.
`GetAttr` y `SetAttrsTagList` no definen atributos en la 1.0 y devuelven
`MLERR_UNSUPPORTED`.

### `LONG MLI_GetInfo(struct MLPlugInfo *info)`

Como `MLV_GetInfo()`, con clase `MLMK_Input`.

### `struct MLInput *MLI_OpenTagList(struct TagItem *tags)`

Empieza a recoger entrada.

- Etiqueta obligatoria: `MLIA_SigMask` (un solo bit).
- Opcionales: `MLIA_Window` (obligatoria para un plugin de teclado y ratón; **no** hace falta en un plugin de mandos, API 1.11),
  `MLIA_SigTask`, `MLIA_GrabMouse`, `MLIA_ErrorPtr`.
- Devuelve: la fuente abierta, o `NULL`.

### `VOID MLI_Close(struct MLInput *input)`

Deja de recoger entrada y suelta el ratón si lo tenía capturado. Admite
`NULL`. Se llama antes de `MLV_Close()`.

### `LONG MLI_Poll(struct MLInput *input, struct MLInputEvent *event)`

Recoge un suceso.

- Devuelve: 1 si ha rellenado `event`, 0 si no queda ninguno.

El programa la llama en bucle hasta que devuelve 0 cada vez que recibe la
señal. Los movimientos de ratón seguidos llegan ya sumados en uno.

`MLIA_SigMask` lleva **un solo bit**. `MLInputKey.Code` es el código de tecla
virtual de Windows sin el prefijo `0x80` del protocolo. Cómo lo hace
`intuition.mlplug`:.

### `LONG MLI_Rumble(struct MLInput *input, ULONG pad, ULONG lowFrequency, ULONG highFrequency)`

Hace vibrar un mando, si puede.

- Devuelve: `ML_OK`, o `MLERR_UNSUPPORTED`.

---

## 5. Plugin de interfaz gráfica — `<nombre>.mlplug`

Cabeceras: `moonlight/gui_plugin.h` y `moonlight/prefs.h`. Tabla:
`sfd/mlgui.sfd`. Posiciones: 1 a 5 comunes; 6 a 16 reservadas; **17
`EditPrefsTagList`, 18 `MessageTagList`; desde la 1.5, 19 `MainRunTagList`, 20 `MainStatusTagList`, 21 `MainClose`**. Lista de preferencias y fichero:
[PREFERENCIAS.md](PREFERENCIAS.md).

Cada plugin de esta clase es un sabor de la interfaz: `mui.mlplug` el primero.
El programa lo carga solo cuando hace falta una ventana.

### `LONG MLG_GetInfo(struct MLPlugInfo *info)`

Como `MLV_GetInfo()`, con clase `MLMK_Gui`. No abre la biblioteca gráfica:
tiene que poder llamarse en una máquina sin MUI instalado.

### `struct MLGui *MLG_OpenTagList(struct TagItem *tags)` y `VOID MLG_Close(struct MLGui *gui)`

`Open` es donde el plugin abre su biblioteca gráfica (`muimaster.library` en
el sabor MUI) y falla con `MLERR_NODEVICE` si no está. `Close` la cierra.
Las dos llamadas de abajo reciben el manejador que devuelve `Open`. Etiquetas
de `Open`: `MLGA_PubScreen`, `MLGA_Title`, `MLGA_ErrorPtr` (común).
`GetAttr` y `SetAttrsTagList` no definen atributos en la 1.0.

### `LONG MLG_EditPrefsTagList(struct MLGui *gui, struct MLPrefSet *set, struct TagItem *tags)`

Abre el editor de preferencias y **no vuelve hasta que el usuario lo cierra**.

- `set`: las descripciones y la copia de trabajo de los valores. El plugin
  cambia `set->Values` y nada más.
- Etiquetas opcionales: `MLGA_PubScreen`, `MLGA_Title`, `MLGA_BadPref`.
- Devuelve: `MLGR_Save`, `MLGR_Use` o `MLGR_Cancel`; o un `MLERR_*` negativo
  si no ha podido abrir la ventana (`MLERR_NODEVICE` si falta la biblioteca
  gráfica).

Lo que el plugin garantiza:

- Un control por cada preferencia, según su tipo: número, casilla, lista de
  opciones, texto. Repartidos en páginas según `Group`.
- Los valores que deja están dentro de `Min` y `Max`, son una de las
  `Choices`, o caben en `MaxLength`.
- Las preferencias con `Suggestions` ofrecen esa lista y dejan además
  escribir otro valor.
- Una preferencia que no conoce la muestra igualmente, con su `Name`, si no
  tiene un texto traducido para ella.
- Con `MLGR_Cancel` los valores pueden haber quedado cambiados: el programa
  descarta la copia.

Un sabor puede dar un control mejor a las preferencias que conozca (un
selector de modo de pantalla para `video.displayid`, uno de modos de AHI para
`audio.ahiunit`). Es mejora del sabor, no obligación.

Lo que hace el programa alrededor de la llamada:

1. Prepara la copia de trabajo a partir de las preferencias en uso y abre el plugin (`MLG_OpenTagList()`).
2. Llama a `MLG_EditPrefsTagList()`.
3. Con `MLGR_Use` o `MLGR_Save`, comprueba las reglas que cruzan varias
   preferencias (por ejemplo, ancho múltiplo de 32). Si alguna falla, enseña
   el motivo con `MLG_MessageTagList()` y vuelve al paso 2 con `MLGA_BadPref`.
4. Escribe el fichero: `ENV:` con Usar, `ENV:` y `ENVARC:` con Guardar.

### `LONG MLG_MessageTagList(struct MLGui *gui, CONST_STRPTR text, struct TagItem *tags)`

Enseña un aviso con un botón de aceptar y espera a que el usuario lo cierre.

- Etiquetas opcionales: `MLGA_Title`, `MLGA_PubScreen`, `MLGA_MessageKind`.
- Devuelve: `ML_OK`, o un `MLERR_*` si no ha podido abrirlo.

### `LONG MLG_MainRunTagList(struct MLGui *gui, struct MLGuiMain *main, struct TagItem *tags)` — posición 19 (desde la API 1.5)

La ventana principal. Abre la ventana, o la rehace con los datos de `main` si ya estaba abierta, y **no vuelve hasta que el usuario pulsa un botón de acción**. La ventana sigue abierta al volver.

- `main`: lista de servidores (`Servers`, `ServerCount`, `ServerSel`), de aplicaciones (`Apps`, `AppCount`, `AppSel`) y estado de las claves (`Paired`). Entrada y salida: el plugin deja lo que el usuario eligió o escribió. `Size` ha de ser al menos `sizeof(struct MLGuiMain)`.
- Etiquetas opcionales: `MLGA_PubScreen`, `MLGA_Title`, `MLGA_Status` (texto inicial de la línea de estado), `MLGA_StartAction` (1.15: acción que el plugin devuelve en cuanto la ventana está abierta; el programa la usa para buscar servidores con la ventana a la vista).
- Devuelve: `MLGX_Exit`, `MLGX_Connect`, `MLGX_Pair`, `MLGX_Refresh`, `MLGX_CloseApp`, `MLGX_Prefs`, `MLGX_Find` o `MLGX_Select` (estas dos desde la API 1.15), `MLGX_AppSel` o `MLGX_Art` (desde la 1.16: otra aplicación elegida; Renovar caratulas); o un `MLERR_*` negativo (`MLERR_NODEVICE` si no se pudo abrir la ventana).
- El plugin resuelve él solo Nuevo, Quitar y cambiar el nombre de un servidor (cambian `main->Servers`). No toca el disco ni la red.

### `LONG MLG_MainStatusTagList(struct MLGui *gui, CONST_STRPTR text, struct TagItem *tags)` — posición 20 (desde la 1.5)

Pone el texto de la línea de estado (`text` NULL = no lo cambia) y deja que MUI atienda lo pendiente **una vez**, sin esperar. Etiqueta `MLGA_Busy` (`TRUE` deshabilita los controles mientras el programa trabaja, `FALSE` los habilita). Devuelve `ML_OK`, o `MLERR_BADPARAM` si no hay ventana.

Desde la 1.33, `MLGA_ScreenName` (`UBYTE *`, un buffer de `MLG_SCREENNAME` = 140 bytes): el plugin escribe en él el nombre de la pantalla publica en la que esta la ventana principal ahora, o una cadena vacia si no esta abierta o su pantalla no es publica. El programa lo pide cada vez que va a abrir otra ventana (editor de preferencias, video en ventana) para que salga en la misma pantalla; un plugin anterior la ignora y el programa pone una cadena vacia en el buffer antes de la llamada.

Desde la 1.34, `MLG_MainStatusTagList` en modo sesion puede devolver `MLGX_ScreenChanged` (una vez): la ventana principal se ha (re)abierto y puede estar en otra pantalla (MUI cierra y reabre las ventanas al iconizar y al cambiar las preferencias: `MUI_Application.doc`, `MUIA_Application_Window`). El plugin MUI la detecta con `MUIM_Notify` sobre `MUIA_Window_Open` (`MUI_Window.doc`, `MUI_Notify.doc`) y `MUIM_Application_ReturnID`. No dice que cambiara: el programa vuelve a pedir `MLGA_ScreenName`, lo compara con la pantalla en que esta el video en ventana y solo si es distinta la mueve (`MLVA_PubScreen` en `MLV_SetAttrsTagList`, API de video 1.34). Desconectar tiene prioridad sobre este codigo. Iconizar y volver a abrir en la misma pantalla no mueve nada, y con la principal iconificada el nombre sale vacio y se ignora. ReAction no lo devuelve: Intuition no avisa de cambios de pantalla ni mueve ventanas por su cuenta.

### `VOID MLG_MainClose(struct MLGui *gui)` — posición 21 (desde la 1.5)

Cierra y suelta la ventana principal. `MLG_Close()` también la suelta si se olvidó.

Un programa de API anterior a la 1.5 no llama a estas tres; un sabor anterior a la 1.5 no las tiene: el programa comprueba `ApiMinor >= 5` y que `lib_NegSize` llegue a la posición 21 antes de ofrecer la ventana (`src/gui_main.c`).

### Sin interfaz gráfica

Si no hay ningún plugin `.mlplug` que se pueda abrir, el programa sigue
funcionando desde el Shell: las preferencias se pueden dar en la línea de
órdenes y los avisos salen por la consola.

---

## 6. El programa visto desde fuera

Cómo se maneja el programa. Tres vías, de la más simple a la más completa;
solo la primera está prevista para la serie 0.1:

1. **Línea de órdenes.** `Moonlight` con una plantilla `ReadArgs`. Borrador:

   ```
   HOST,ACTION/K,APP/K,PIN/K,WIDTH/N,HEIGHT/N,FPS/N,BITRATE/N,CODEC/K,AUDIO/K,GUI/K,WINDOW/S,VERBOSE/S,SET/M,USE/S,SAVE/S
   ```

   (La 0.1.6 añadió `SET/M` —cualquier preferencia por su nombre, p. ej.
   `SET video.fps=60`—, `USE/S` y `SAVE/S`, que escriben `ENV:` y `ENVARC:`.)

   `ACTION` es `STREAM` (por omisión cuando exista; en la 0.1.6 es `SHOW`,
   que lista las preferencias), `PAIR`, `UNPAIR`, `LIST`, `QUIT` o
   `PREFS`, que abre el editor de preferencias con el sabor elegido. `AUDIO`
   y `GUI` eligen plugin para esa vez (`AUDIO=paula`, `GUI=mui`). Lo
   que no se da en la línea se toma de las preferencias. El código de retorno
   sigue la costumbre de AmigaOS (0, 5, 10, 20).
2. **Tipos de herramienta** del icono, con los mismos nombres.
3. **Puerto ARexx** (decisión D-6), para manejarlo desde scripts.
