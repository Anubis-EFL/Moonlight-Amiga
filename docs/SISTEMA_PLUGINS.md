# Sistema de plugins: un contrato único para todas las clases (propuesta 0.3, 25.11.2026)

Objetivo: que Vídeo, Audio, Entrada, Mandos, Interfaz y Red (nueva) se comporten igual de cara al programa. Lo que cambia entre clases es **solo su tabla de funciones**; todo lo demás (descubrir, elegir, abrir, medir señales, procesos, avisar, cerrar, volver atrás) es común.
Estado (25.11.2026, 0.3.2 paso 1): **implementado, sin compilar ni probar**, solo las etiquetas del contrato (`MLPA_*`, API 1.30, `include/moonlight/types.h`) y `PLG_OpenAll` (C3); ningún plugin las usa todavía. Lo demás es propuesta: nada más está implementado. Lo marcado [SIN VERIFICAR] no lo he podido comprobar en el código o en las fuentes.

## 1. Lo que ya es común hoy (API_PLUGINS.md, comprobado)

- Ficha común `MLPlugInfo` (Size, Magic, ApiMajor/Minor, Kind, Name, Description, Priority) y las 5 funciones comunes (GetInfo, OpenTagList, Close, GetAttr, SetAttrsTagList), 11 posiciones reservadas, clase desde la posición 17.
- Descubrimiento en 8 pasos (§3 de API_PLUGINS): listar, abrir, ficha, comprobar, medir tabla, anotar, elegir, usar. Hasta anotar el plugin no toca hardware.
- **Esqueleto de biblioteca único** (`plugins/common/plugcore.c`, enlazado tal cual por todos los plugins): ficha `Resident`, `LibInit/Open/Close/Expunge` y tabla de saltos. Neptune hace lo mismo con su `classes/class_main.c` (§6), así que esto ya está al nivel de lo documentado.
- Etiqueta común `MLPA_ErrorPtr`; error de apertura `MLERR_NODEVICE` cuando falta una dependencia.
- Regla 7.5: sin retrollamadas; el plugin hace `Signal()` sobre un bit compartido y el programa recoge con una llamada (`MLI_Poll`, cola de vídeo); lo que reserve señales de forma pesada vive en proceso propio.
- Solo se añade por el final; un plugin con `MINOR` menor sigue valiendo (§4).

## 2. Lo que NO es común hoy (los huecos que hacen el sistema incoherente)

| Hueco | Hoy | Consecuencia |
|---|---|---|
| Coste en señales | solo se mide desde fuera (`SigProbe`) | nadie sabe quién gasta las 16 de la principal |
| Desde qué tarea se llama | lo dice cada clase aparte (vídeo: `Submit` desde otra tarea, siempre la misma) | no hay forma uniforme de saberlo |
| Elegir el plugin | prefs `MLPID_Module*` por clase; la capacidad la pregunta cada clase (`MLV_QueryCodec`, `MLA_GetCaps`) | la red sería un tercer caso distinto |
| Prioridad de los procesos propios | `PriorityFor` solo da prioridad explícita a hilos `Audio*` y `Video*`; el resto hereda la del creador | un plugin con proceso propio hereda lo que no ha elegido |
| Avisar de un problema | no hay canal; el programa se entera por fallos de llamada | la red necesita avisar de pérdida (parte B) |
| Volver atrás | solo `ML_SPLITRECV` en la red | sin norma por clase |

**Comprobado en `src/plugin.c` (`PLG_Open`, 25.11.2026):** hoy el programa recorre `PROGDIR:Plugins`, llama solo a `GetInfo` de cada uno, se queda con **uno** (el nombrado, o el de mayor `Priority`, y a igualdad el de nombre anterior) y devuelve ese. **No llama a `OpenTagList` para elegir ni prueba el siguiente si falla.** Las palabras `auto`, `off` y `none` ya están reservadas como nombres.
Consecuencia: la elección de C3 (probar en orden y que decida `OpenTagList`) es un **cambio nuevo** en `PLG_Open`, no algo que ya exista; hay que decirlo así en la 0.3.2.

## 3. El contrato común (lo que añade 0.3)

Seis reglas, iguales para todas las clases. Cada una se añade por el final (API 1.x).

**C1. Coste en señales declarado.** Atributo común `MLPA_SigUsed` (señales reservadas en la tarea que llama a `Open`). El programa lleva el presupuesto (mínimo 2 libres) y **avisa antes** de arrancar (0.3.5: avisa y arranca; no se impide, porque con 1 libre aún funciona). Lo que declara el plugin es **solo lo que reserva su propio código**; lo que gasten las bibliotecas que abre se mide en el programa (`SigProbe`/`SigFree`). Un plugin que no lo conoce responde `MLERR_UNSUPPORTED` y se mide como hoy.

**C2. Desde qué tareas se llama (decidido 25.11.2026: definido por lo que el sistema documenta).**
El sistema **no tiene una regla general** de «qué tarea puede llamar a una biblioteca»; lo que documenta son recursos **ligados a una tarea**:
- una señal reservada con `AllocSignal` «solo vale para la tarea que la reservó» y se libera desde esa misma tarea (`exec.doc`, AllocSignal y FreeSignal);
- `bsdsocket.library` ata su base **al proceso que la abre** (`bsdsocket.doc`, OpenLibrary): «cada cliente tendrá que reabrir la biblioteca» y obtener su propia base; compartir una base entre procesos es una **extensión** (`SBTC_CAN_SHARE_LIBRARY_BASES`) con límites documentados: el `errno` se vuelve difícil y la entrega de señales solo funciona para el proceso que la configuró.

Por eso el atributo común `MLPA_Threading` **no inventa categorías: dice cuál de esas ataduras tiene el plugin**. Cuatro valores:
- `OPENER`: el manejador guarda algo ligado a la tarea que hizo `Open` (una señal, un puerto de mensajes, una base de biblioteca). Solo se llama desde esa tarea. (Hoy: interfaz, entrada, mandos; audio [SIN VERIFICAR].)
- `FIXED`: lo usa una sola tarea, que puede no ser la que abrió, y siempre la misma (hoy: `Submit` de vídeo, lo dice su propia regla).
- `PER_TASK`: puede llamarlo cualquier tarea, pero **cada una se registra** con una llamada de entrada y otra de salida (en la red, `ThreadEnter`/`ThreadLeave`), porque el plugin ata una base a cada tarea, como pide `bsdsocket.library` por defecto. (Nuevo: `bsdsocket_unshared`.)
- `ANY`: cualquier tarea a la vez, sin registrarse; el plugin protege su estado con semáforos y no guarda nada ligado a una tarea. (Nuevo: `bsdsocket_shared`, con el `errno` entregado por gancho como documenta `SBTC_ERROR_HOOK`.)

El programa comprueba la regla antes de llamar (en depuración) y no tiene que adivinarla. Si falta el atributo, vale `OPENER` (la más estricta). **Lo que es mío y no del sistema** es la lista de cuatro nombres; lo documentado es la atadura de cada recurso a su tarea.

**C3. Elección uniforme.** Preferencia `module.<clase>` = `auto` | nombre | `off`.
- `auto`: se ordena por `Priority` (como hoy); el programa llama a `OpenTagList` en ese orden, **el primero que abre gana**, y `MLERR_NODEVICE` significa «no es para esta máquina o esta pila: pasa al siguiente». Es lo que hace Poseidon con sus clases (§6). Para las clases que hoy eligen solo con la ficha (vídeo, audio, entrada, mandos, interfaz) no cambia nada visible: siguen teniendo un candidato válido; el cambio de `PLG_Open` es compatible hacia atrás.
- Regla de las clases: **un plugin solo abre si está SEGURO** de que sirve (Poseidon: «solo reclamar lo que se entiende»); si duda, `MLERR_NODEVICE`.
- `off` solo existe en clases que conservan su camino antiguo (red); no se ofrece donde no hay.
- La pregunta de capacidad (`MLV_QueryCodec`, `MLA_GetCaps`) sigue siendo de la clase.

**C4. Procesos propios.** Un plugin puede tener los procesos que quiera, pero:
- los crea en `Open` y los termina antes de volver de `Close` (ya vigente);
- **el programa propone la base y el plugin la usa o la ajusta**: etiqueta común de apertura `MLPA_TaskPri` (prioridad base de los procesos del plugin) y `MLPA_TaskStack` (pila mínima). Es el modelo de Poseidon (§6): un valor global por defecto para los subprocesos y cada uno se sube o baja si lo necesita. Así el perfil por pila (A.7) se decide en un sitio y no en cada plugin. La receta de arranque, aviso y parada, solo con llamadas documentadas, está en **5b**. Un plugin puede imponer un **suelo** propio documentado (Neptune: 10 para lo que alimenta `input.device`); es un mínimo, nunca un tope. Nunca se hereda sin querer (hoy `PriorityFor` solo fija las de `Audio*`/`Video*`);
- atributo común de solo lectura `MLPA_TaskInfo` para registrar en el registro de la sesión nombre, prioridad y pila de cada proceso suyo;
- el camino de cada elemento (paquete, fotograma, muestra) no manda **un mensaje por elemento**: cola compartida + `Signal()`, o llamada directa desde el hilo que recibe;
- no espera ni libera la señal compartida.

**C5. Avisos de problemas.** Sin retrollamadas (7.5): el plugin expone su estado con `GetAttr` y el programa lo consulta en su vuelta. Atributo común `MLPA_Health` (0 = bien, 1 = degradado, 2 = caído) y, opcional, `MLPA_HealthText`. Los avisos al usuario siguen saliendo por la interfaz (`MLGA_Notice`, parte B); el plugin nunca abre ventanas propias.
La red lo usará primero (pérdida de paquetes); las demás clases lo adoptan si les sirve.
**Base documentada (decidido 25.11.2026):** consultar el estado con un `GetAttr` es el modo de las fuentes leídas: `AHIsub_GetAttr` devuelve datos del driver (`ahi_sub.doc`), `usbGetAttrs` permite «consultar las clases y su estado» (`neptune_class.doc`) y `intuition.library` tiene `GetAttr` (`intuition.doc`). El NDK también tiene el modo contrario (BOOPSI avisa con `OM_NOTIFY`), pero obliga a retrollamadas, que nuestra regla 7.5 descarta. Lo único mío son los valores 0/1/2 de `MLPA_Health`.

**C6. Ciclo de vida seguro.** Dos reglas, tomadas de AHI (§6):
- Un `OpenTagList` que falla **no deja nada que liberar**: ni procesos, ni señales, ni bibliotecas abiertas; y el programa no llama a `Close` con un manejador que no se abrió.
- `Close` es seguro si el plugin ya estaba parado o a medias. Los procesos propios se terminan antes de volver (ya vigente).

**Extensión sin crecer la tabla (opcional, a decidir).** Poseidon reduce la interfaz de sus clases a tres vectores (`GetAttrs`, `SetAttrs`, `DoMethod`) y añade métodos nuevos sin tocar la tabla. La nuestra ya tiene 11 posiciones reservadas; se podría usar una como `ML?_DoMethod(handle, method, args)` común. No lo propongo para la 0.3 (no hay un caso que lo pida), solo lo dejo anotado.

## 4. Estado de cada clase frente al contrato

| Clase | C1 | C2 | C3 | C4 | C5 | C6 |
|---|---|---|---|---|---|---|
| Red (nueva) | desde el primer día | `ANY` (shared) / `PER_TASK` (unshared) | `auto`/nombre/`off` | los hilos de recepción llaman directo | sí | sí |
| Mandos | declara | `OPENER` | ya por nombre | proceso propio previsto | no | revisar |
| Vídeo | declara | `OPENER` (corregido 27.11.2026: leyendo el código, la señal de `videocodec.library` es de la tarea que abre y la regla del plugin es abrir, enviar y cerrar desde la misma) | ya por nombre y códec | último en moverse | opcional | revisar |
| Audio | declara | `OPENER` [SIN VERIFICAR: hay que comprobar si guarda señales o puertos] | ya por nombre | medir antes | no | revisar |
| Entrada | declara | `OPENER` | ya por nombre | medir antes | no | revisar |
| Interfaz | declara | `OPENER` | ya por nombre | se queda en la principal | no | revisar |

C6 «revisar» = comprobar que `Open` no deja nada a medias si falla (no medido). "Declara" = el plugin responde `MLPA_SigUsed` y `MLPA_Threading`; es un cambio pequeño por plugin y no cambia su comportamiento.

## 5. Cómo se introduce (decidido 25.11.2026: el mismo contrato en TODOS los plugins)

Criterio del usuario: **coherencia con todos los plugins**. Se aplica así:
1. **0.3.2** lleva el contrato común (C1–C6 en las cabeceras y en el programa) y la red como primer usuario.
2. **0.3.4 (nueva): todos los plugins existentes adoptan el contrato** en una sola versión: declaran `MLPA_SigUsed` y `MLPA_Threading` (con el valor que corresponda, comprobado leyendo su código), `Open` que falla no deja nada (C6), y los que tienen procesos propios usan prioridad/pila propuestas por el programa (C4, receta 5b). **Sin cambiar su comportamiento**: es declarar y ordenar, no mover trabajo. Rollback: los atributos son opcionales; un plugin sin declarar sigue valiendo.
3. **Dónde corre cada trabajo** (en la tarea que llama o en un proceso del plugin) sigue una **misma regla para todas las clases** (señales pesadas o bloqueo, traspaso sin un mensaje por elemento, medida que no empeora). Que la regla sea común no significa que todas las clases acaben con procesos propios: **la latencia por elemento es lo que decide**, y eso se mide con el mismo guion para todas.

Vuelta atrás del contrato: los atributos nuevos son opcionales, así que el programa nuevo con plugins viejos y al revés es el caso normal (API_PLUGINS.md §4.3).

## 5b. Forma documentada de arrancar, avisar y parar un proceso de plugin (solo lo que dice el NDK 3.2)

Receta para C4, usando únicamente llamadas con su autodoc en tu disco (`NDK3.2\Autodocs`). Lo que no está documentado se dice aparte.

| Paso | Qué se hace | Dónde lo dice el NDK |
|---|---|---|
| Crear el proceso | `CreateNewProc` con `NP_Entry`, `NP_Name`, `NP_Priority`, `NP_StackSize`. Valores por defecto: prioridad = la del padre, **pila 4000 bytes**, nombre «New Process». Hay que fijar prioridad y pila siempre. | `dos.doc` CreateNewProc |
| Avisar «estoy listo» | El padre (la tarea que llama a `Open`) hace `AllocSignal(-1)`; el hijo hace `Signal(tareaPadre, 1<<bit)`; el padre hace `Wait(1<<bit)`. Si el hijo avisa antes de que el padre espere, **la señal queda anotada** y el `Wait` vuelve enseguida: no hace falta `Forbid`. | `exec.doc` AllocSignal, Signal («si no espera, las señales quedan anotadas»), Wait |
| No gastar señal de forma permanente | El padre hace `FreeSignal` **justo al volver del `Wait`**, en la misma tarea que la reservó. La señal cuesta 1 solo durante `Open`; en régimen no cuenta en el presupuesto de C1. | `exec.doc` FreeSignal (debe liberarse desde la tarea que la reservó) |
| Parar | `Signal(hijo, SIGBREAKF_CTRL_C)`; el hijo la comprueba con `SetSignal`/`Wait` y sale. Es la convención que el propio NDK usa en sus ejemplos y que los datatypes exigen. | `exec.doc` (ejemplo de `SetSignal` con `SIGBREAKF_CTRL_C`), `datatypes.doc` |
| Saber que terminó | Lo que ya usa el programa (`PltJoinThread`, con semáforo) vale; además `NP_ExitCode`/`NP_ExitData` dan una función que se ejecuta al morir el proceso. | `exec.doc` ObtainSemaphore, `dos.doc` CreateNewProc |
| Señal a un proceso desde una interrupción | `Signal` es segura desde interrupciones. | `exec.doc` Signal |

**Lo que no está documentado, y por tanto no se usa:**
- `SIGB_SINGLE` como señal de aviso sin reservarla (lo hace Neptune): el NDK no la describe, solo dice que es el mismo bit que `BLIT` (`exec/tasks.h`).
- **Pasar un dato al punto de entrada** de `NP_Entry`: no he encontrado en `dos.doc` ningún parámetro para eso (`NP_Arguments` es una cadena y la propia documentación avisa de que en V36 estaba rota). Hay que decidir cómo se entrega la estructura de arranque al hijo (por ejemplo, un puntero en la base del plugin protegido por semáforo, que el hijo copia nada más empezar). **Es una decisión de diseño, no algo que el NDK prescriba; se cierra en D-14 reutilizando lo que ya funciona en el programa.**
- Cuánto tarda un proceso en estar «listo» y cuánta pila hace falta: no lo dice el NDK; se mide.

**Licencias de lo leído.** Neptune se distribuye bajo la AROS Public License 1.1 (su fichero `LEGAL`), DOpus 4 bajo GPL v2 o posterior, DOpus 5 bajo APL, y el NDK es documentación de desarrollo. De Neptune, DOpus y AHI solo tomo ideas de diseño: no copio código ni texto. La receta de arriba usa solo llamadas del sistema y se escribe desde cero.

## 6. Cómo lo hacen otros programas de Amiga (lo que dicen sus fuentes y documentación)

Solo se recoge lo que pone en el texto leído; la lectura es mía y puede ser incompleta. Nada de esto copia código: son ideas de diseño.

| Fuente (dónde la leí) | Qué documenta | Qué aprovecho |
|---|---|---|
| **AHI**, `Developer/docs/ahi_sub.doc` (tu disco, `temp\AHI`) | Un driver de audio es una biblioteca con funciones `AHIsub_*`. Dice la capacidad con **banderas devueltas** en `AllocAudio` (mezcla, temporización, grabar…). Si no entiende un atributo, devuelve el **valor por defecto** que le pasa AHI. Pone su versión de driver igual a la de la función más nueva que usa. `FreeAudio` debe ser seguro aunque `AllocAudio` fallara o no se llamara. Para el trabajo pesado crea su tarea o interrupción y le avisa con señal: «no mezclar dentro de una interrupción de hardware». Los números de modo llevan el identificador de hardware repartido por el autor. | C6 (ciclo de vida); atributo desconocido = respuesta definida, nunca fallo; versión = la de lo que se usa; capacidad por banderas (ya la usamos con `MLV_QueryCodec`) |
| **Poseidon / Neptune**, `docs/neptune_class.doc` y `neptune.library-architecture.md` (tu disco, `temp\neptune-usb-stack`) | Las clases son bibliotecas. La pila **ofrece cada dispositivo a las clases por orden de prioridad** (`UCCA_Priority`) y la clase decide si lo reclama; solo debe reclamar lo que entiende. Las estructuras son privadas y se accede por `GetAttrs`/`SetAttrs`. Interfaz de tres vectores (`GetAttrs`, `SetAttrs`, `DoMethod`) para añadir métodos sin romper. «Una clase debería crear **un subproceso por instancia**.» Los subprocesos nacen a una prioridad global por defecto con 32 KB de pila y cada uno se ajusta (el de relevo sube a 21, otros bajan a 0). Versión de clase: «usa la 1; si cambia la interfaz, la pila pedirá la 2». | C3 (probar en orden, decide el plugin), C4 (prioridad y pila propuestas por el programa), la extensión por `DoMethod` |
| **Neptune, código de las clases**, `classes/class_main.c`, `common.h`, `bootmouse/bootmouse.class.c` (tu disco) | Todas las clases comparten **un esqueleto** (ficha `Resident` con prioridad propia, `Open/Close/Expunge`, tres vectores) parametrizado en la compilación; el `Expunge` puede **negarse** («ahora no») y se le vuelve a pedir. El arranque de un subproceso es un **apretón de manos**: el padre lanza, espera una señal del hijo, y el hijo avisa cuando está listo; para parar, se manda `CTRL_C` al hijo y se espera su aviso. Las clases que alimentan `input.device` suben su tarea a **al menos 10** porque los manejadores de DOS están en 5 y `input.device` en 20; es **un suelo, no una imposición**: si el valor global es mayor, gana ese. El apretón de manos usa `SIGB_SINGLE` y **no reserva ninguna señal con `AllocSignal`** (el código tiene la reserva comentada). | C4 con suelo propio por plugin; apretón de manos de arranque y parada (ver nota). **Nota:** ni `exec.doc` ni `dos.doc` del NDK mencionan `SIGB_SINGLE`; la cabecera `exec/tasks.h` solo dice que es el mismo bit que `BLIT` (bit 4). Que sirva para esto en nuestras máquinas **no está verificado**; no lo adopto hasta probarlo |
| **BOOPSI**, `NDK3.2/Autodocs/intuition.doc` (`MakeClass`) | Las clases públicas necesitan nombre y números de atributo **registrados** antes de publicarse. | Nuestros `MLMK_*`, `MLPA_*` y los de cada clase siguen en un único registro (ya lo dice API_PLUGINS.md §9); a terceros se les reserva un rango |
| **BOOPSI / datatypes**, `datatypes.doc` («una subclase **debe** pasar los métodos que no conoce a su superclase») y `utility.doc` (`NextTagItem`: se saltan `TAG_IGNORE`/`TAG_SKIP`, se encadena `TAG_MORE`) | Lo desconocido se ignora o se pasa; no se rechaza. | Ya lo cumplimos con las etiquetas; lo dejo escrito como regla para atributos y llamadas nuevas |
| **Directory Opus 5**, `External Module Definition` y `ipc.doc` del SDK (**solo fragmentos de la búsqueda web**: el sitio no me dejó abrir las páginas enteras) | Los módulos son bibliotecas `.module` en `DOpus5:Modules`, con dos puntos de entrada obligatorios (uno que se ejecuta y otro que **identifica** el módulo y sus funciones). Opus recorre el cajón al arrancar y llama a la identificación de cada uno. Los módulos se lanzan como **procesos IPC** y reciben un puntero al IPC principal y una **función de retorno** hacia el programa. Hay una bandera para que el programa espere a que el módulo termine su arranque. | Confirma el esquema biblioteca + identificación + procesos propios. Difiere de nosotros en las **retrollamadas** (Opus las usa; nosotros no, API_PLUGINS.md 7.5); lo dejo como está y anoto que existe |
| **Directory Opus 4**, fuente GPL (SVN de SourceForge, r632, `diropus4-code-r632-dopus4-os3`; leído `include/dopus/dopusmessage.h` y `DOpus_Disk/diskop.c` y `data.c`) | Sus módulos **no son bibliotecas sino programas aparte** (`DOpus_Disk`, `DOpus_Print`, `ConfigOpus`…). El programa los lanza con una letra de operación y, opcionalmente, `&nombredepuerto`: el nombre del puerto de mensajes público del principal. Abren `dopus.library` pidiendo una versión mínima (18) y, si falta, terminan sin más. Piden datos al principal con **un mensaje por petición** (`DOpusMessage`: número de orden + puntero a datos): crean un puerto de respuesta temporal, envían (con `FindPort` y `PutMsg` dentro de `Forbid`/`Permit`) y esperan la respuesta. Hay solo cinco órdenes (`GETVIS`, `UPDATEDRIVE`, `GETNEXTFILE`, `UNSELECTFILE`, `GETPRINTDIR`) y cinco para la configuración. **Sin principal** (sin puerto) el módulo sigue con valores por defecto y los toma de la pantalla pública. | C6 (lo que falla, falla sin colgar al resto) y la idea de **valores por defecto cuando el principal no contesta**; confirma que los mensajes entre procesos se usan para **órdenes raras, no por elemento**, que es nuestra regla de A.6. No cambia el contrato |

**Licencias.** DOpus 4: la cabecera de sus ficheros dice GPL versión 2 «o cualquier versión posterior»; DOpus 5 se publicó con la APL de Amiga (la web de BlitterStudio la llama «APL 1.1»), que **no es GPL**. Aquí solo se toman ideas de diseño, no código. El proyecto sigue con la licencia pendiente (D-5 de NOTAS) y `moonlight-common-c` es GPL-3.0; no mezclo texto o código de esas fuentes.

**Lo que NO he leído en tu disco** (por si quieres que lo mire): el código fuente de AmigaOS 3.1 (`3.1src\os-source`), Picasso96 (`Picasso96Develop`, drivers `.card`), MUI/MCC (clases con su propio ciclo de vida), `AmiSSL` y el resto de las clases de Neptune (de código solo leí el esqueleto, `common.h` y `bootmouse`).

### Qué cambia en la propuesta por haberlo leído
1. C3: pasa de «suposición» a «cambio de `PLG_Open`», con el modelo de Poseidon como respaldo.
2. C4: la prioridad y la pila las **propone el programa** (`MLPA_TaskPri`, `MLPA_TaskStack`), como Poseidon, para que el perfil por pila de A.7 viva en un sitio.
3. C6 nueva: el ciclo de vida de AHI.
4. Atributo desconocido = respuesta definida (AHI devuelve el valor por defecto): hoy devolvemos `MLERR_UNSUPPORTED`, que es equivalente siempre que el programa lo trate como «no hay dato», no como fallo.

## 7. Decisiones (25.11.2026)

| N.º | Decisión | Estado |
|---|---|---|
| D-10 | C2: cuatro valores (`OPENER`, `FIXED`, `PER_TASK`, `ANY`) definidos por la atadura de recursos a tareas que documenta el sistema | **cerrada** (a petición del usuario: legal al sistema) |
| D-11 | C4: el programa propone prioridad y pila; el plugin las usa o impone un suelo propio documentado | **cerrada** (sí) |
| D-12 | C5: estado por `GetAttr` (`MLPA_Health`) | **cerrada** (con base documentada en AHI, Poseidon e Intuition) |
| D-13 | Coherencia con todos los plugins: mismo contrato en todos (0.3.4); dónde corre cada trabajo, misma regla y medida | **cerrada** |
| D-14 | Cómo se entrega la estructura de arranque a un proceso (5b): **el mismo mecanismo que ya usa el programa en `PltCreateThread` (`src/plat/plat_thread.c`)**: semáforo de arranque, estructura «pendiente» en una variable que el hijo copia al empezar, aviso con la señal que reservó el padre y se libera al volver del `Wait`. Ese mecanismo lleva en uso en el Amiga en todas las versiones con hilos. En los plugins se pone **una sola copia en `plugins/common`** (junto a `plugcore.c`), igual para todos | **cerrada** (25.11.2026), con las condiciones de abajo |

Condiciones de D-14 (lo que no es seguro por sí solo):
1. **El hijo avisa en todos los caminos**, también si falla al arrancar; si no, el padre se queda esperando para siempre. Un hijo que se cuelga antes de avisar no se puede evitar; solo se puede reducir lo que hace antes de avisar a copiar y avisar.
2. **El hijo nunca toma el semáforo de arranque** (el padre lo tiene hasta el aviso): si lo tomase, bloqueo mutuo.
3. **Si `AllocSignal` del padre da -1** (la tarea sin señales libres), `Open` falla con un error claro y sin dejar nada.
4. **Lo que no se prueba aquí:** hay que compilarlo y probarlo en el Amiga; en el sandbox no se compila.
5. No se usan `NP_NotifyOnDeath` ni `NP_Synchronous`: `dostags.h` del NDK 3.2 dice que **no funcionan todavía**. Tampoco existe un tag para entregar datos al punto de entrada (no hay equivalente a `NP_EntryData`); lo he mirado en `dostags.h`.

## 0.3.5 (27.11.2026): estado del contrato en los plugins existentes

Todos los plugins responden `MLPA_Threading` (`OPENER`). Responden también `MLPA_SigUsed`: audio 1 (puerto del dispositivo), `gip` **1 por mando abierto**, `lowlevel` 0, entrada 0 o 1 (1 con el ratón capturado), vídeo (`videocodec` y `videocodecwin`) 2 propias. Los plugins de interfaz no declaran `MLPA_SigUsed` (no está medido).
