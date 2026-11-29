# Mandos: diseño

*[Read in English](en/GAMEPADS.md)*

Versión del documento: 0.3.33. Describe cómo el programa y los plugins de mandos hacen que un mando conectado al Amiga se vea en el servidor como un mando Xbox. **Nada de esto está compilado con vbcc ni probado en el Amiga** salvo lo que se dice expresamente. Lo que no se ha podido comprobar está marcado **(SIN COMPROBAR)**. El plugin de mandos Xbox One por USB tiene su propio documento: [MANDOS_GIP.md](MANDOS_GIP.md).

## 1. Qué se quiere

Que un mando conectado al Amiga se vea en el servidor (Sunshine) como un mando Xbox y se pueda jugar con él, sin tocar el teclado ni el ratón. Partes:

| Parte | Qué |
|---|---|
| **K3a** | El **programa**: traducir sucesos de mando, mandarlos al núcleo, llevar la máscara de mandos y abrir plugins de mandos. |
| **K3b** | `lowlevel.mlplug`: puertos de joystick del Amiga y mandos USB que la pila Neptune/Poseidon publica por `lowlevel.library` (apartado 4). |
| **K3c** | Plugins de mandos **USB directos** (Xbox One por GIP: [MANDOS_GIP.md](MANDOS_GIP.md); Xbox 360 por `arosx.library`, apartado 6) y **vibración**. |

## 2. Lo que dice el núcleo (`Limelight.h` de moonlight-common-c y Moonlight Embedded 2.7.1)

- `LiSendMultiControllerEvent(uint8 numero, uint16 mascaraActivos, int botones, uchar gatI, uchar gatD, short izqX, izqY, derX, derY)`: `numero` 0 a 15 con Sunshine (0 a 3 con GFE); `mascaraActivos` lleva un bit por mando presente. **Quitar un mando** = evento vacío con su bit a 0 en la máscara.
- `LiSendControllerArrivalEvent(uint8 numero, uint16 mascara, uint8 tipo, uint32 botonesSoportados, uint16 capacidades)`: es lo **recomendado** para avisar de un mando nuevo. Si el servidor no lo admite, el núcleo lo convierte en un evento vacío. Tipos: `LI_CTYPE_XBOX` (1) etc.; capacidades: `LI_CCAP_ANALOG_TRIGGERS` (1), `LI_CCAP_RUMBLE` (2)...
- Botones: `A_FLAG` 0x1000, `B_FLAG` 0x2000, `X_FLAG` 0x4000, `Y_FLAG` 0x8000, `UP_FLAG` 1, `DOWN_FLAG` 2, `LEFT_FLAG` 4, `RIGHT_FLAG` 8, `LB_FLAG` 0x100, `RB_FLAG` 0x200, `PLAY_FLAG` 0x10, `BACK_FLAG` 0x20, `LS_CLK_FLAG` 0x40, `RS_CLK_FLAG` 0x80, `SPECIAL_FLAG` 0x400.
- Moonlight Embedded (`main.c`, `evdev.c`): (1) **antes de `/launch`** cuenta los mandos y manda `gcmap`/`remoteControllersBitmap` con un bit por mando (`1`, `3`, `7`...); (2) al primer cambio de un mando le asigna **el primer número libre**, manda la llegada y luego el estado; (3) solo manda estado cuando algo cambia; (4) al desconectar manda el evento vacío con el bit a 0.
- `MLInputPad`, `MLIT_Pad` y `MLIT_PadArrival` están en `input_plugin.h` (formato tipo Xbox: botones `MLIP_*`, gatillos 0 a 255, palancas −32768 a 32767).

## 3. El programa

### 3.1 Plugins de mandos

- Preferencia **`module.pad`** (`MLPID_ModulePad` = **54**, texto): nombre corto del plugin de mandos (`lowlevel`, `gip`...). `auto` (por omisión) = **todos** los plugins de la clase `MLMK_Pad` (apartado 3.8); `off`/`none` = sin mandos. En `Moonlight`: `PAD/K`.
- `input.viewonly` («no enviar teclado, ratón ni mandos») también apaga los mandos.
- Un plugin de mandos tiene la misma interfaz que `intuition.mlplug` (clase de entrada, ver `INTERFACES.md`). **API 1.11:** `MLIA_Window` deja de ser obligatoria para los plugins de mandos. `MLI_GetAttr` define dos atributos de solo lectura: `MLIA_PadCount` (`MLIA_Base + 5`; mandos presentes ahora) y `MLIA_PollMs` (`MLIA_Base + 6`; cada cuántos milisegundos hay que llamar a `MLI_Poll`; 0 = el plugin avisa por la señal, como `intuition`). Un plugin que no los conoce da `MLERR_UNSUPPORTED` y el programa lo trata como «sin mandos».
- El plugin **no crea tareas ni retrollamadas**; solo corre cuando el programa llama a `MLI_Poll()`.

### 3.2 Orden en la sesión

1. **Antes de `/launch`**: se abre el plugin de mandos (sin ventana), se lee `MLIA_PadCount` y se calcula `lp.gamepadMask` (un bit por mando, desde el bit 0). Si no hay plugin o no abre: máscara 0, aviso, y el flujo sigue sin mandos.
2. Con el flujo en marcha (junto a `OpenInput()`): se envía la llegada de cada mando presente.
3. En el bucle: el programa llama a `MLI_Poll()` del plugin de mandos cuando toca (3.4) y envía cada suceso en el acto (sin cola ni colchón).
4. Al cerrar: se envía la baja de cada mando y se cierra el plugin **antes** que el vídeo (igual que `intuition`).

### 3.3 Traducción (módulo puro `src/stream/padmap.c`, probado en el PC)

| Suceso | Llamada |
|---|---|
| `MLIT_PadArrival` presente | asigna el **primer número libre** (0 a 15) al `Index` del plugin, pone su bit en la máscara y llama a `LiSendControllerArrivalEvent(numero, mascara, LI_CTYPE_XBOX, botonesSoportados, capacidades)` |
| `MLIT_Pad` | `LiSendMultiControllerEvent(numero, mascara, botones, gatI, gatD, izqX, izqY, derX, derY)` con los `MLIP_*` pasados a `*_FLAG` uno a uno |
| `MLIT_PadArrival` ausente | quita el bit y manda el evento vacío; libera el número |

- Un `Index` desconocido en `MLIT_Pad` se trata como llegada implícita (como hace Moonlight Embedded).
- Si ya hay 16 mandos, el nuevo se descarta con aviso. Al final se cuenta (`Mandos:`).
- `MLIP_*` → `*_FLAG`: A, B, X, Y, Up, Down, Left, Right, Start→`PLAY_FLAG`, Back→`BACK_FLAG`, LeftShoulder→`LB_FLAG`, RightShoulder→`RB_FLAG`, LeftStick→`LS_CLK_FLAG`, RightStick→`RS_CLK_FLAG`, Guide→`SPECIAL_FLAG`.
- `botonesSoportados` y `capacidades` de la llegada: **hoy se envían los de un mando Xbox sin gatillos analógicos ni vibración** (`botonesSoportados` = A, B, X, Y, cruceta, Start, Back, hombros, pulsar palancas; `capacidades` = 0), salvo que el plugin declare la vibración de gatillos (API 1.31, ver `MANDOS_GIP.md`).
- **Opción `input.padstick`** (`MLPID_InputPadStick` = **32**, opción `dpad`/`left`/`both`, por omisión `dpad`): muchos juegos de PC no andan con la cruceta. `dpad` = la dirección va solo a la cruceta, `left` = va solo a la palanca izquierda (±32767), `both` = a las dos. Se aplica en `padmap.c` y **solo cuando la palanca del eje está en reposo** (valor 0): si el mando tiene palanca analógica real, manda ella. Se decide en el programa, no en el plugin, para que valga con cualquier mando.

#### 3.3.1 Zona muerta de las palancas

Con un mando Xbox One en reposo las palancas dan entre ±600 y ±1100 sobre 32767 (2 a 3 %) y, al soltarlas, tardan 15 a 30 lecturas en asentarse. Sin zona muerta el valor pasaría tal cual al servidor, que además lo recibiría como cambio de estado cada vez que bailase el ruido. La zona muerta está en `padmap.c`, una sola vez para todos los plugins:

- **Opción `input.paddead`** (`MLPID_InputPadDead` = **33**, número 0 a 50, por omisión **8**): porcentaje del recorrido (32767) que se ignora. **0 = desactivada**: el valor pasa tal cual. Vale para las dos palancas.
- **Radial con reescalado** (Microsoft, *Getting Started With XInput*, y J. Sutphin, *Doing Thumbstick Dead Zones Right*): se mira la **magnitud del vector** (x, y), no cada eje por separado, para no cortar las diagonales. Con `dz` = umbral en unidades de 32767: si `x² + y² <= dz²` la salida es (0, 0). Si no, con `m` = √(x² + y²) (entero, por abajo) y `m'` = (m − dz)·32767 / (32767 − dz), la salida es (x·m'/m, y·m'/m) redondeada, **sin salto** al cruzar el umbral (m = dz da 0). La dirección se conserva. Cada componente se limita a −32768 a 32767.
- **Sin coma flotante y sin raíz en reposo**: el caso habitual (palanca dentro de la zona) son dos multiplicaciones y una comparación; la raíz solo se calcula fuera de la zona (raíz entera de 32 bits, algoritmo por bits). `x² + y²` cabe en 32 bits sin signo (máximo 2·32768² = 2³¹). Los productos se hacen en `unsigned long` con el signo aparte: máximo |x|·m' ≈ 2·10⁹ (< 2³²). Sin E/S ni reserva de memoria.
- **Orden**: la zona muerta se aplica **antes** de la regla de `input.padstick`, que solo sustituye por la cruceta cuando el eje está en 0. No toca gatillos ni botones.
- **Efecto secundario bueno**: el ruido de reposo ya no cambia el estado, así que `ML_PadMapEvent` deja de mandar un evento al servidor por cada oscilación (cuenta `Repeated`).
- **8 % por omisión**: el reposo medido es un 3 %, y los 24 % y 26,5 % de XInput (7849 y 8689) son la zona que los juegos de Windows ya aplican por su cuenta; esta es previa y no los sustituye (se suman sin problema porque la salida arranca en 0). Subirla es cosa de quien tenga un mando gastado.
- `padmap.c` ofrece `ML_PadDeadZone(&x, &y, dzRaw)` (pura, la que prueba el PC) y `ML_PadMapSetDeadZone(m, pct)` (pct fuera de 0 a 50 se limita).
- Precisión: la raíz entera es por abajo, así que la salida difiere de la de coma flotante en **3 unidades de 32767 como máximo** (0,01 %); comprobado en el PC con 384 000 puntos y seis umbrales contra una referencia con `hypot`.
- Pruebas en el PC (`test_padmap`): reposo → 0, justo en el umbral → 0, continuidad, máximo → 32767/−32768 en los cuatro ejes, la diagonal conserva el ángulo, esquina cuadrada limitada, 0 % = paso directo, y el ruido de reposo no genera estados nuevos.

### 3.4 Cuándo se llama a `MLI_Poll()` del plugin de mandos

`lowlevel.library` **no avisa**: hay que leer el puerto. Con `MLIA_PollMs` > 0 el programa arma un temporizador con ese periodo y llama a `Poll` en cada aviso. `lowlevel` y `gip` piden **8 ms** (125 lecturas por segundo, unos 4 ms de latencia media del mando; `ReadJoyPort` solo lee registros). Es el único retardo de este camino y es del tamaño de un refresco, no un colchón. El plugin solo devuelve un `MLIT_Pad` **cuando el estado cambió**. El plazo del `Wait` de la tarea principal es `min(HOUSEKEEP_MS, MLIA_PollMs)` y el `Poll` del plugin de mandos corre en cada vuelta del bucle.

### 3.5 Herramientas y salida

- `module.pad`; `Moonlight`: `PAD/K`; línea final `Mandos: N presentes, M sucesos enviados, K rechazados por el núcleo`.

### 3.6 Pruebas

En el PC: `test_padmap` (asignación de números, máscara, llegada/baja, mapa de botones, `padstick`, saturaciones, zona muerta 3.3.1). En el Amiga: sin compilar ni probar.

### 3.7 Clase propia para los mandos (API 1.13)

**Problema que resuelve:** con `module.input` vacío, el programa elegía «el plugin de mayor prioridad» de la clase `MLMK_Input`; en un empate (`ML_PRIORITY_SOFTWARE` los tres) gana el primero que lista el sistema de ficheros. Con `lowlevel` y `gip` en la misma clase, si salía un plugin de mandos la sesión lo abría como teclado y ratón: abría bien, pero no leía ninguna de las dos cosas.

**Diseño:**
- Clase nueva `MLMK_Pad` = 5 (`include/moonlight/types.h`), con **la misma tabla de 18 posiciones, las mismas funciones y las mismas etiquetas** que `MLMK_Input` (`input_plugin.h`, `sfd/mlinput.sfd`). Solo cambia `MLPlugInfo.Kind`.
- `lowlevel.mlplug` y `gip.mlplug` declaran `Kind = MLMK_Pad`; `intuition.mlplug` sigue en `MLMK_Input`.
- El programa abre el teclado y el ratón con `PLG_Open(MLMK_Input, ...)` y los mandos con `PLG_Open(MLMK_Pad, ...)`. Un plugin de una clase **nunca** puede salir elegido para la otra, tenga la prioridad que tenga.
- `module.input` = `auto` elige el de mayor prioridad **entre los de teclado y ratón**; `module.pad` = `off` es sin mandos.
- `min_positions` (`src/plugin.c`) pide 18 posiciones a `MLMK_Pad`, igual que a `MLMK_Input`.
- Compatibilidad: un plugin de mandos hecho con la API 1.12 (clase 3) ya **no** se encuentra como plugin de mandos: hay que recompilarlo.

### 3.8 Varios plugins de mandos a la vez y cambio en caliente

**Qué se quiere:** poder usar a la vez un mando por `lowlevel` (puertos del Amiga y mandos HID de Neptune) y uno por `gip` (Xbox One), arrancar **sin** el mando enchufado y enchufarlo o cambiarlo con el flujo en marcha, sin tocar las preferencias.

**Preferencia.** `module.pad` vale **`auto` por omisión**. Un nombre abre solo ese plugin; `off` = sin mandos.

**`auto` = todos.** Para los mandos, `auto` abre **todos** los plugins de la clase `MLMK_Pad` que abran (hasta 4, en el orden alfabético de `PLG_List`). Los que no abren (p. ej. `gip` sin `neptune.library`) se saltan con un aviso y no paran la sesión.

**Sesión (`session.c`).**
- Cada plugin abierto es una **fuente** con su propio flujo; la señal es una sola (`PadSigBit`, compartida: un plugin que avisa por señal la da al mismo bit).
- Antes de `/launch`: máscara = suma de `MLIA_PadCount` de todas las fuentes (con tope `ML_PM_MAX`). Con 0 mandos la sesión sigue igual y **sigue consultando**: un mando que llegue después se anuncia al servidor como llegada (`LiSendControllerArrivalEvent`, apartado 3.3).
- El `Index` de cada suceso se compone antes de pasarlo a `padmap.c`: `(fuente << 8) | Index del plugin`. `padmap.c` no cambia: ya reparte el primer número libre por `PluginIndex` (16 bits). Así dos plugins con «mando 0» no chocan.
- Ritmo de consulta: `min` de los `MLIA_PollMs` distintos de 0; el `Poll` de **todas** las fuentes corre en cada vuelta.
- Al cerrar: baja de todos los mandos presentes y cierre de todas las fuentes antes que el vídeo.

**`lowlevel.mlplug`:** `ReadJoyPort` se lee en cada `Poll` y el plugin entrega `MLIT_PadArrival` al enchufar y al desenchufar un puerto (apartado 4).

**`gip.mlplug`:** búsqueda en caliente en `Poll`, una vez por segundo y solo si hay una ranura libre (ver `MANDOS_GIP.md`, apartado 5). **SIN COMPROBAR** en el Amiga: que Neptune deje reclamar un dispositivo recién enchufado desde `Poll` sin esperar a que termine de configurarlo.

**API:** `MLIA_PadCount` dice los mandos **al abrir**; los de después llegan solo como sucesos.

**Pruebas.** En el PC: `test_padmap` con dos fuentes (índices compuestos: dos «mando 0» de fuentes distintas reciben números distintos; la baja de uno no toca al otro).

**Apuntado:** un `hid.mlplug` propio (parser de descriptores HID y reclamar la interfaz que ya tiene `hid.class`) y una página «Mandos» aparte en la interfaz.

## 4. `lowlevel.mlplug`

Fuentes: `lowlevel.doc` y `libraries/lowlevel.h` del NDK 3.2, y de **Neptune** (`rondoval/neptune-usb-stack`, versión 6.3): `README.md`, `include/libraries/lowlevel_ext.h` (extensión de Chris Hodges) y `docs/lowlevel.doc.patch`.

### 4.1 Qué ve `lowlevel.library`

- Los puertos 0 a 3 del Amiga (joystick, pad CD32, ratón) **y**, con Neptune/Poseidon, **los mandos USB que reconoce su clase HID** (el `README` de Neptune dice que en una `lowlevel.library` anterior a la 40.27 «los mandos no tienen palanca analógica ni vibración, pero siguen funcionando como joystick y pad CD32»).
- Lectura digital: `ReadJoyPort(0..3)`; `JP_TYPE_GAMECTLR`/`JOYSTK`/`MOUSE`/`UNKNOWN`/`NOTAVAIL`; botones `JPF_BUTTON_RED/BLUE/GREEN/YELLOW/FORWARD/REVERSE/PLAY` y dirección. **Solo hay 7 botones y la dirección**: Back, pulsar las palancas y Guide no llegan por esta vía (la documentación de AROS dice que `ReadJoyPort` ignora los botones 8 a 12; **SIN COMPROBAR en Neptune**).
- Extensión analógica (`lowlevel_ext.h` de Neptune): `ReadJoyPort(puerto + JP_ANALOGUE_PORT_MAGIC)` (`1<<16`) devuelve `JP_TYPE_ANALOGUE` con **dos ejes de 8 bits sin signo** (`JP_XAXIS_MASK` `255<<0`, `JP_YAXIS_MASK` `255<<8`), «no necesariamente centrados en 128», más los mismos 7 botones. Es **una sola palanca**. Si la clase HID no está cargada, devuelve `JP_TYPE_NOTAVAIL`. Hace falta `lowlevel.library` 40.27 o posterior.
- Vibración (no se usa): `SetJoyPortAttrs` con `SJA_RumbleSetSlowMotor` (`SJA_Dummy+100`), `SJA_RumbleSetFastMotor` (`+101`), `SJA_RumbleOff` (`+102`).

### 4.2 Qué hace el plugin

- Abre `lowlevel.library` (V40). **Solo llama a `ReadJoyPort`** (con y sin `JP_ANALOGUE_PORT_MAGIC`); no instala interrupciones (`AddKBInt`, `AddVBlankInt`, `AddTimerInt` quedan fuera) y **no llama a `SetJoyPortAttrs`** (no fuerza tipos en un puerto que puede tener el ratón). El autodoc dice que `ReadJoyPort` solo la puede ejecutar **una tarea a la vez** y que la primera llamada por puerto adquiere recursos (hay que llamarla desde una tarea o proceso, no desde una interrupción): se llama siempre desde la tarea principal, en `Open` y en `Poll`.
- **El ratón se ignora.** Solo cuentan `JP_TYPE_GAMECTLR` y `JP_TYPE_JOYSTK`. Detectar un joystick o un ratón «requiere varias llamadas y algo de movimiento» (autodoc); un pad CD32 se detecta de inmediato. `Open` hace unas pocas lecturas seguidas sin esperar y los mandos que aparezcan después se avisan con `MLIT_PadArrival` en un `Poll` posterior.
- **Analógico:** si la versión de `lowlevel.library` es ≥ 40.27 y la lectura con `JP_ANALOGUE_PORT_MAGIC` da `JP_TYPE_ANALOGUE`, el plugin lee también los ejes y los da como **palanca izquierda** (`(valor - 128) * 256`). El centro real no está garantizado, así que se toma como centro la primera lectura. Si no, solo digital. Ni palanca derecha ni gatillos analógicos por esta vía: siempre 0.
- Traducción digital **(SIN COMPROBAR el diseño físico del pad CD32 y cómo la clase HID reparte los botones de un mando USB)**:

| Entrada | Salida |
|---|---|
| rojo / azul / amarillo / verde | A / B / X / Y |
| adelante / atrás | RB / LB |
| Play | Start |
| dirección | cruceta (`MLIP_Up`...) |
| joystick: fuego (rojo) / segundo botón (azul) | A / B |

- `MLIA_PadCount` y `MLIA_PollMs` (8) según 3.1. `Index` = número de puerto (0 a 3), estable. Sin Back, Guide ni pulsar palancas (no existen por esta vía).
- La lógica de traducción está en una cabecera pura (`ll_map.h`), probada en el PC (`test_llmap`, 127 comprobaciones); lo que toca `lowlevel.library` solo se prueba en el Amiga.
- `Poll` lee los cuatro puertos una vez por vaciada de la cola; una baja se da tras 64 lecturas seguidas sin mando (~0,5 s a 8 ms) porque un joystick se detecta con varias lecturas; el eje Y de lowlevel se invierte (SIN COMPROBAR). **Lee también el puerto 0, donde puede estar el ratón del sistema** (el autodoc admite la lectura).

## 5. Decisiones por omisión

1. La dirección va **solo a la cruceta** por omisión; opción `input.padstick` (3.3).
2. Mapa de colores del pad CD32 como en 4.2.
3. Consulta cada **8 ms** (sin parámetro).

## 6. Lo que no se hace y lo que queda apuntado

- No se hacen sensores, panel táctil, batería ni LED desde el programa. La vibración está en `MANDOS_GIP.md` (apartado 7); `lowlevel.mlplug` no vibra.
- **Xbox One por USB:** no lo atiende ninguna clase de Neptune. La clase `arosx` solo se engancha a interfaces de clase 255, subclase 93, protocolo 1 (Xbox 360/XInput; `classes/arosx/arosx.class.c`). El Xbox One habla GIP (clase 255, subclase 71, protocolo 208) y no es HID, así que ni `arosx` ni `hid` lo cogen, y por `lowlevel` no aparecería nada. Por eso existe `gip.mlplug`: ver [MANDOS_GIP.md](MANDOS_GIP.md).
- **`arosx.library`** (Neptune; mandos Xbox 360 por cable o con receptor) da el mando completo: `struct AROSX_GAMEPAD` {botones `AROSX_GAMEPAD_*` con los mismos valores que los `*_FLAG` del núcleo, gatillos 0 a 255, palancas de 16 bits} y eventos de conexión/desconexión (`AROSX_AddEventHandler`, con un puerto de mensajes). Un `arosx.mlplug` se ajustaría casi uno a uno a `MLInputPad`. **Sin hacer.** Hay que ver si se puede consumir sin tareas ni retrollamadas (parece que sí: solo se leen los mensajes en `Poll`; SIN COMPROBAR).
- En `arosx.class.c` hay un esbozo de paquete de vibración **comentado** (8 bytes por el endpoint de salida, copiados de un informe de entrada): es solo un borrador, no un paquete probado.
- **Licencias:** los controladores de Linux `xone` y `xpad` son GPL-2.0. No se copia código de ellos; solo se toman datos de formato donde la documentación pública no los trae.
