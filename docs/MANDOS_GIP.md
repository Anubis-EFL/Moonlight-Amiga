# Mandos Xbox One por USB: el plugin `gip.mlplug`

*[Read in English](en/GAMEPAD_GIP.md)*

Versión del documento: 0.3.33. Explica cómo habla el plugin `gip.mlplug` con un mando Xbox One por cable y por qué está hecho como está. **Nada de esto está compilado con vbcc ni probado en el Amiga** salvo lo que se dice expresamente que se comprobó con un mando real.

## 1. Qué es y qué cubre

- Plugin de la clase `MLMK_Pad` (mandos; API 1.13) llamado `gip`: `gip.mlplug`.
- Habla **GIP** (Gaming Input Protocol, documentado por Microsoft en MS-GIPUSB, septiembre de 2024) **por USB con cable**: Xbox One (incluido el modelo 1537), Xbox One S/X, Xbox Series y mandos de terceros que presenten la interfaz GIP (clase 255, subclase 71, protocolo 208) y manden el informe de entrada estándar (comando 0x20).
- **Fuera de alcance:** Xbox 360 (otro protocolo, `arosx`, apartado 8), mandos inalámbricos con el adaptador de Microsoft, Bluetooth, volantes, guitarras, pedales, auriculares y audio, autenticación (comando 0x06) y los comandos no citados aquí.

## 2. Cómo se llega al dispositivo (Neptune/Poseidon)

Según `neptune.library/neptune.sfd`, `docs/neptune.doc` y `classes/arosx/arosx.class.c` (Neptune 6.3):

1. `OpenLibrary("neptune.library")`. Todo acceso a un dispositivo exige una «ligadura de aplicación» (`psdClaimAppBinding`).
2. Buscar: con `psdLockReadPBase()`, recorrer con `psdFindDevice(NULL, ...)` / `psdGetNextDevice` y mirar interfaces con `psdFindInterface` (clase, subclase, protocolo); `psdUnlockPBase()` al terminar.
3. Reclamar: `psdClaimAppBindingA` con `ABA_Device` y `ABA_ReleaseHook`. **El hook es obligatorio.**
4. Pipes: `psdAllocPipe(pd, msgport, pep)` para el punto de entrada de interrupción (IN) y el de salida (OUT); `psdAllocPipe(pd, mp, NULL)` para control (EP0).
5. Entrada sin esperar: `psdSendPipe(pp, buf, len)` deja la transferencia en marcha y vuelve en el acto; `psdCheckPipe(pp)` dice si ha terminado sin bloquear; `psdGetPipeError`/`psdGetPipeActual` dan el error y los bytes. Nunca `psdDoPipe` sobre el punto de entrada (se queda esperando datos).
6. Cierre: `psdAbortPipe` + `psdWaitPipe` + `psdFreePipe` y `psdReleaseAppBinding`. Si se desenchufa con pipes abiertos, Neptune responde `IOERR_ABORTED` y no libera hasta cerrar el último pipe.

### El hook y la regla de «sin retrollamadas»

Los plugins no crean tareas ni dejan retrollamadas. Neptune obliga a entregar un `struct Hook` que **su propia tarea** llama al desenchufar. Excepción mínima, documentada en `API_PLUGINS.md`: el hook solo escribe `Gone = TRUE` en la estructura del plugin y nada más (no libera, no llama a la pila, no señala). Todo lo demás (abortar, liberar, avisar al programa con la baja del mando) lo hace `MLI_Poll` desde la tarea principal. El hook debe vivir tanto como la ligadura. Los `MsgPort` de `psdAllocPipe` se crean con `CreateMsgPort` **sin** pedir señal (`psdCheckPipe` basta).

## 3. El protocolo GIP (lo que se usa)

Fuente: MS-GIPUSB (Microsoft, 26.09.2024). No se copia código de los controladores de Linux `xone` y `xpad` (GPL-2.0): de ellos solo se han tomado datos de formato donde el documento de Microsoft no los trae. El documento de Microsoft **no incluye** las tablas del *Protocol Control* (ACK) ni del *Guide Button Status* (0x07): esos dos puntos vienen de `xone`/`xpad` y de pruebas con el mando.

### 3.1 Interfaz USB y cabecera

- Interfaz de datos nº 0: clase 0xFF, subclase 0x47, protocolo 0xD0, un punto de **interrupción IN** y uno de **interrupción OUT**, paquetes de 64 bytes, sondeo hasta 4 ms.
- Cabecera: `tipo (1)` · `banderas (1)`: bit 7 Fragment, bit 6 InitFrag, bit 5 System, bit 4 ACME (pide ACK), bits 2:0 índice de expansión (0 = el mando) · `secuencia (1)` (1 a 255; el 0 está reservado) · `longitud` (1 byte; si el bit 7 está activo ocupa más bytes, apartado 9).
- Varios mensajes pueden ir en una transferencia («coalesced»).

### 3.2 Mensajes usados

| Tipo | Sentido | Qué |
|---|---|---|
| 0x02 Hello | mando → host | Cada 500 ms hasta que el host responde; carga de 28 bytes (DeviceID, VID, PID, versiones). Es el único mensaje que manda un mando recién conectado. |
| 0x05 Set Device State | host → mando | `05 20 seq 01 00` = **Start**: el mando pasa a activo y empieza a mandar entrada. |
| 0x20 Gamepad Input | mando → host | Informe de entrada (3.3). |
| 0x07 Guide Button Status | mando → host | Botón Guide: bit 0 del primer byte de la carga = pulsado. |
| 0x01 Protocol Control (ACK) | host → mando | Para mensajes fragmentados o que piden ACK (apartado 9). |
| 0x09 vibración | host → mando | Apartado 7. |
| 0x0A LED | host → mando | Apartado 10. |

El host responde al Hello con una petición de metadatos o directamente con Start; el plugin usa Start. Si Neptune enumeró el mando antes de que el plugin reclamara la interfaz, el Hello ya pasó y no vuelve: por eso el plugin envía *Start* nada más abrir, sin esperar al Hello, y lo repite cada 500 ms durante la espera de `Open` (hasta 3 veces) mientras no llegue ningún mensaje. Un Hello posterior provoca otro Start.

### 3.3 Informe de entrada estándar (carga de 14 bytes, paquete de 18)

| Offset del paquete | Campo |
|---|---|
| 0–3 | cabecera (0x20, banderas 0x00, secuencia, 0x0E) |
| 4 | botones bajos: **0x80 Y, 0x40 X, 0x20 B, 0x10 A, 0x08 View, 0x04 Menu**, 0x02 Keep Alive, 0x01 reservado |
| 5 | botones altos: **0x80 pulsar palanca der., 0x40 pulsar palanca izq., 0x20 RB, 0x10 LB, 0x08 cruceta der., 0x04 izq., 0x02 abajo, 0x01 arriba** |
| 6–7 / 8–9 | gatillo izquierdo / derecho, u16 little-endian, **0–1023** |
| 10–11, 12–13 | palanca izquierda X, Y: i16 LE, −32768 a +32767 |
| 14–15, 16–17 | palanca derecha X, Y |

El documento de Microsoft no dice si arriba es positivo en Y: se toma como XInput (arriba = positivo, lo que quiere `MLInputPad`) con una constante `GIPM_Y_INVERT` para cambiarlo. Se pueden añadir datos de fabricante detrás de los 14 bytes: se ignoran. Conversión: gatillo `u10 → u8` con `v >> 2`; Menu → Start, View → Back; el Guide va por el mensaje 0x07 y se pega a `MLIP_Guide`. El modo de la cruceta (`input.padstick`) lo aplica el programa, no el plugin.

## 4. Lógica pura (`gip_map.h`, probada en el PC)

Sin llamadas a Neptune; solo bytes de entrada y estructuras de salida:

- `gip_next_msg(buf, len, &msg)`: valida la longitud y devuelve comando, opciones, secuencia, longitud y bytes consumidos. Un mensaje cortado o con longitud mayor que lo recibido se descarta.
- `gip_build_ack(...)`, `gip_build_power_on(...)`, `gip_build_rumble4(...)`, `gip_build_metadata_req(...)`: construyen los paquetes de salida.
- `gip_input_to_pad(payload, len, &MLInputPad)`: informe 0x20 → botones `MLIP_*`, gatillos 0–255, palancas. Una longitud menor que 14 se descarta (nunca se lee fuera).
- `gip_virtual_key(payload, len, &guide)`: 0x07 → Guide pulsado o suelto.

Las pruebas (`make hostgip`) usan vectores de bytes construidos a mano desde estas tablas: **prueban el código, no el protocolo**; la prueba del protocolo es el mando real.

## 5. El plugin (`gip_plugin.c`)

- Abre `neptune.library` (6.x o posterior; si no está, `MLERR_NODEVICE`). Las llamadas a Neptune están escritas a mano desde `neptune.sfd` en `gip_calls.h`.
- `OpenTagList`: busca interfaces GIP, reclama los dispositivos (hasta 4), reserva pipes IN y OUT y envía el encendido. `MLIA_PadCount` = mandos reclamados que ya han mandado un Hello (se esperan hasta ~1,5 s en `Open`, sin tarea, con `psdCheckPipe` y `psdDelayMS` corto). La búsqueda es una función aparte, `attach_new`, que también corre en `Poll` una vez por segundo para los mandos que se enchufan después.
- `Poll` (cada 8 ms, `MLIA_PollMs`): por mando, si `Gone` → aborta, cierra y da la baja; si la lectura de entrada ha terminado → procesa los mensajes (los ACK salen con `psdSendPipe` sobre el pipe OUT, sin esperar) y vuelve a lanzar la lectura. Sin E/S bloqueante en el camino caliente.
- Los dos pipes de interrupción se crean con `PPA_AllowRuntPackets = TRUE`. Sin esa marca Neptune da `UHIOERR_RUNTPACKET` a toda lectura que devuelva menos de lo pedido, y GIP manda paquetes de 5 a 18 bytes leídos con un búfer de 64: todo informe corto se tiraría como error.
- `Close`: aborta y espera cada pipe y libera ligaduras y pipes. Es el único sitio donde se bloquea. El puerto pasa a `PA_SIGNAL` justo antes de abortar, porque `psdAbortPipe` y `psdWaitPipe` esperan con `Wait()` y `ReplyMsg` sobre un puerto `PA_IGNORE` no da señal. Después se consulta cada pipe con `psdCheckPipe` cada 10 ms, como mucho 500 ms; si un pipe no termina, no se libera ni su búfer ni su puerto (una fuga pequeña es mejor que liberar memoria que el controlador aún puede escribir).
- `Index` = ranura del mando (0–3), estable mientras esté conectado.

## 6. Lo que sigue sin comprobarse

1. Qué pasa al desenchufar con el hook, y si `psdClaimAppBinding` falla porque otra clase tiene ya el dispositivo (ninguna clase de Neptune reconoce GIP, pero `hid` o `rawwrap` podrían intentarlo).
2. El sentido de Y en las palancas y el valor máximo real de los gatillos en otros mandos.
3. Si hace falta confirmar (ACK) el informe del Guide en otros modelos (apartado 3.2).
4. El coste de `psdCheckPipe` cada 8 ms en el 68k de Emu68.
5. Que Neptune deje reclamar desde `Poll` un dispositivo recién enchufado sin esperar a que termine de configurarlo (si la interfaz aún no aparece, la búsqueda siguiente la encuentra).

## 7. Vibración

`ConnListenerRumble(numero, baja, alta)` (16 bits cada uno) llega por el hilo del núcleo; se guarda en una estructura por mando y `MLI_Rumble` la entrega desde la tarea principal. En GIP es el *Direct Motor Command* (MS-GIPUSB 3.1.5.6.1): paquete `09 00 seq 09` y carga de 9 bytes: `00` (comando), mapa de motores (bit 0 vibración derecha, bit 1 izquierda, bit 2 impulso derecho, bit 3 impulso izquierdo), cuatro niveles **0–100 %** (impulso izq., impulso der., vibración izq., vibración der.), duración (1–255, pasos de 10 ms; 0 cancela todo), retardo y repeticiones.

Plan: baja frecuencia → vibración izquierda, alta → derecha (`v * 100 / 65535`), duración máxima (2,55 s) y reenvío cada 2 s mientras el nivel no sea 0. Con todos los niveles a 0 la duración es 0 (cancela). Al cerrar la sesión el motor se para solo al caducar la última orden (≤ 2,55 s). No se declara `LI_CCAP_RUMBLE` en la llegada del mando.

### 7.1 Gatillos y máscara `0F`

Con un mando Xbox One 045e:02d1, enviando órdenes de vibración y mirando qué motor se mueve:

- Máscaras `01` (derecha) y `02` (izquierda): vibran los motores de la empuñadura.
- Máscara `08`: vibra el gatillo izquierdo. **Máscara `04`: no vibra el gatillo derecho.** Con `0C` o `0F` sí vibran los dos. La causa no se conoce (hipótesis: el firmware exige los dos bits de gatillo a la vez).
- `xone` usa siempre la máscara `0F` y deja los gatillos a 0.

Por eso **toda orden de vibración del plugin lleva la máscara `0F` y los cuatro niveles** (`gip_build_rumble4`).

API 1.31: función **opcional** `MLI_RumbleTriggers(input, pad, izquierdo, derecho)` en la posición 19 (-138; 0 a 65535 cada nivel). Los plugins con la tabla de 18 posiciones no la tienen: el programa solo la llama si `ApiMinor >= 31` y `lib_NegSize >= (4 + 19) * 6`, y declara `LI_CCAP_TRIGGER_RUMBLE` en la llegada del mando solo entonces.

### 7.2 El mando acepta la vibración tras un enchufe nuevo

Un mando que ya estaba arrancado (sin Hello) ignora la vibración durante un tiempo; el plugin reenvía la orden cada 2 s y acaba funcionando. `psdResetDevice` (el equivalente del `usb_reset_device` de xone) no se usa: en las pruebas dio un Guru (80000004).

## 8. Apuntado, no hecho

- **`arosx.mlplug`** (Xbox 360): `arosx.library` entrega una `struct AROSX_GAMEPAD` completa (botones iguales a los del núcleo, gatillos 0–255, palancas de 16 bits) y avisa por `MsgPort` (`AROSX_AddEventHandler`). Encaja casi uno a uno en `MLInputPad`; se leerían los mensajes en `Poll`, sin tarea ni retrollamada. Sin comprobar.
- Mandos de otras familias, Bluetooth, audio de los auriculares.

## 9. Cabecera completa, fragmentos y ACK

Lo que llega hoy cabe siempre en un paquete: Hello (comando 0x02, carga de 28 bytes), Status (0x03, carga de 4) e informe (0x20, carga de 14). Ninguno lleva ACME, fragmentos ni longitud de más de un byte. En cambio la respuesta de **Metadata** (comando 0x04; el host la pide con `04 20 seq 00`) es larga y va fragmentada. El plugin no la pide.

Formato (MS-GIPUSB 2.2.10, 2.2.10.4, 3.1.5.2, 3.1.5.5.4; `xone` coincide):

| Campo | Regla |
|---|---|
| Longitud de la carga y TLO | enteros de 7 bits por byte, el bajo primero; bit 7 = «sigue otro byte»; máximo 4 bytes |
| Fragment (bit 7) | tras la longitud va el campo TLO |
| InitFrag (bit 6) | TLO = longitud **total** (primer fragmento); sin él, TLO = **desplazamiento** del fragmento |
| ACME (bit 4) | el primer y el último fragmento piden ACK; los de en medio, normalmente no |
| Cierre | `04 A0 seq 00` + TLO = longitud total: fragmento de carga 0 en el desplazamiento = total («Metadata Complete») |
| Cabecera hacia el mando | longitud par (se rellena con la extensión); hacia el host puede ser impar: al leer no se supone relleno |

**ACK** (comando 0x01, carga de 9 bytes; el documento de Microsoft da el tamaño y que el primer byte es el código de control, el resto viene de `xone`): `[0]` 0, `[1]` comando confirmado, `[2]` banderas de la respuesta (System + índice de expansión; no las del mensaje confirmado), `[3..4]` bytes recibidos seguidos (little endian), `[5..6]` 0, `[7..8]` bytes que faltan (little endian; 0 sin fragmentos). Cabecera del ACK: `01`, System, **la misma secuencia que el mensaje confirmado**. Se confirma el primer fragmento, el último y los que tengan ACME; un fragmento fuera de orden se descarta y se contesta con lo recibido seguido. Según `xpad`, el Xbox One S exige confirmar el informe del Guide cuando su byte de banderas vale 0x30, o lo reenvía sin parar.

**Guide** (comando 0x07, carga de 2 bytes): `[0]` pulsado/suelto, `[1]` código de tecla virtual 0x5B. El plugin lee solo `[0]` bit 0.

`gip_map.h` tiene, además de `gip_next_msg()` (el que usa el plugin), `gip_varint`, `gip_next_msg_x` (longitud variable y TLO) y `struct GipAsm`/`gip_asm_feed` (reensamblado de fragmentos, con un tope de 1024 bytes por mensaje; descarta lo que llega fuera de orden o de otra secuencia o comando). `test_gipmap` tiene 110 comprobaciones, con controles negativos y una pasada con AddressSanitizer/UBSan. **El plugin todavía no pide Metadata, no reensambla y no envía ACK**: esta lógica es una base para una opción futura que pida Metadata y vuelque los bytes al registro.

## 10. LED del botón Xbox

El Metadata de un mando 045e:02d1 (190 bytes, fragmentado, con ACK del primer y del último fragmento) declara que el mando **acepta** los comandos 1, 4, 5, 6 y **10** (LED) y que **envía** 1, 2, 3, 4, 6 y 7 (Guide). La orden de LED de MS-GIPUSB 3.1.5.5.7, `0A 20 seq 03 | 00 patrón intensidad` (sin ACK), funciona en ese mando: patrón 0 apaga, 1 enciende, 2 parpadea, y la intensidad (0 a 47) cambia el brillo. El estado persiste cuando el programa suelta el mando.

El plugin no toca el LED salvo que exista la variable de entorno `MLGIPLED`:

| Valor | Efecto |
|---|---|
| (sin variable) | No se envía ninguna orden de LED. |
| `off` | Tras cada Start, LED apagado. |
| `1` a `47` | Tras cada Start, LED encendido con esa intensidad. |
| cualquier otra cosa | Se ignora. |

Al cerrar un mando cuyo LED tocó el plugin se manda una última orden: encendido con intensidad 20 (`GIPM_LED_RESTORE_LEVEL`), esperando hasta 200 ms. **No se conoce la intensidad de fábrica**; 20 es la que se probó. Si el mando se desenchufa o el programa muere, no hay orden de cierre. Es una variable de entorno y no una preferencia porque la clase de plugins de mandos aún no recibe opciones del programa.
