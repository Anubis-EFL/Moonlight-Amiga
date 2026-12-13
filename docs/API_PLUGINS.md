# API de plugins

Versión del documento: 0.1.5 (16.11.2026) — **API de plugins 1.0**, propuesta
pendiente de congelar (apartado 10).

Este documento es la definición de cómo el programa y sus plugins hablan
entre sí. Es el documento del que cuelgan los demás: las cabeceras de
`include/moonlight/` y las tablas de `sfd/` lo cumplen, y
[INTERFACES.md](INTERFACES.md) describe función a función lo que hace cada
clase. Si dos documentos se contradicen, manda este; si una cabecera se
contradice con este, hay que corregir la cabecera.

La idea que lo ordena todo: **la API tiene vida propia**. Su número no es el
de la versión del programa. Sacar una versión nueva de Moonlight no toca la
API; tocar la API es una decisión aparte, rara, y casi siempre solo
*añade*.

---

## 1. Qué promete esta API

1. Un plugin compilado hoy con la API 1.0 **funciona con cualquier versión
   futura del programa que hable la generación 1**, sin recompilar.
2. Un programa compilado hoy **sigue pudiendo cargar cualquier plugin de la
   generación 1**, también los escritos mucho después.
3. Lo publicado **no se cambia de sitio, de número ni de significado**: ni
   una función, ni un registro, ni un campo, ni una etiqueta, ni un código de
   error. Solo se añade, y siempre por el final de lo que ya hay.
4. Las cuatro clases de plugin (vídeo, audio, entrada, interfaz) **comparten
   la misma forma**. Quien sabe cargar y manejar una, sabe cargar las demás.

Si alguna vez hiciera falta romper algo de esto, es una generación nueva
(`ML_API_MAJOR` 2), con plugins que se distinguen a la hora de cargarlos y
sin tocar la generación 1 (apartado 4).

---

## 2. Qué es un plugin

Un plugin es una **biblioteca compartida de AmigaOS** (`exec.library`), con
su `Resident`, su tabla de funciones y su base, como cualquier `.library`.
Se abre con `OpenLibrary()` y se cierra con `CloseLibrary()`. No es un
ejecutable, no es un fichero de datos, y no lleva nada enlazado de forma
estática de lo que ya ofrece el sistema o una biblioteca de terceros.

Tres reglas de presentación, iguales para todos:

| Regla | Valor |
|---|---|
| Dónde está | `PROGDIR:Plugins/`, dentro del cajón del programa. Es el único sitio donde se busca: no se instalan en `LIBS:`. |
| Cómo se llama el fichero | `<nombre>.mlplug`. **Una sola extensión** para todas las clases. |
| Cómo se sabe qué clase es | Por su ficha (`MLPlugInfo.Kind`), nunca por el nombre del fichero ni por la extensión. |

El cajón se llama `Plugins` por ser un nombre que en Amiga no se confunde con
nada (ni con módulos de música ni con las bibliotecas del sistema).

### 2.1 Cómo se construye un plugin

Todo plugin se hace con las mismas tres piezas, de `plugins/common/` y de su
propia carpeta (`plugins/<nombre>/`):

| Pieza | Qué es | Quién la escribe |
|---|---|---|
| `plugstart.s` | primer código del fichero: devuelve error si alguien lo ejecuta como programa | común, no se toca |
| `plugcore.c` | la ficha `Resident` y las funciones del sistema (iniciar, abrir, cerrar, descargar, la reservada) y las posiciones 6 a 16 | común, no se toca |
| los ficheros del plugin | sus funciones, la tabla `ml_functable` y cuatro símbolos: `ml_libname`, `ml_libid`, `ml_functable`, `ml_plugdef` | cada plugin |
| `plugend.s` | marca el final del código (`rt_EndSkip`) | común, no se toca |

Se enlazan en ese orden y sin biblioteca de C (`-nostdlib`). Lo que el autor de
un plugin necesita saber está en `include/moonlight/plugdef.h`. El programa
llama a un plugin ya abierto con las declaraciones de
`include/moonlight/plugin_calls.h` (las cinco comunes valen para las cuatro
clases porque ocupan las mismas posiciones).

Las clases de la API 1.0:

| `Kind` | Constante | Para qué | Cabecera | Tabla |
|---|---|---|---|---|
| 1 | `MLMK_Video` | decodificar y mostrar el vídeo | `video_plugin.h` | `sfd/mlvideo.sfd` |
| 2 | `MLMK_Audio` | decodificar y reproducir el audio | `audio_plugin.h` | `sfd/mlaudio.sfd` |
| 3 | `MLMK_Input` | recoger teclado, ratón y mandos | `input_plugin.h` | `sfd/mlinput.sfd` |
| 4 | `MLMK_Gui` | la interfaz gráfica, en un sabor | `gui_plugin.h` | `sfd/mlgui.sfd` |
| 5 | `MLMK_Pad` | mandos (0.1.109, API 1.13): misma tabla y mismas etiquetas que `MLMK_Input`, pero clase aparte | `input_plugin.h` | `sfd/mlinput.sfd` |

Un plugin pertenece a **una** clase. Lo que decide el programa con él es
nuestro asunto (preferencias, prioridades); lo que el plugin hace por dentro
es el suyo.

---

## 3. Cómo se descubre y se carga un plugin

Pasos exactos, en este orden. Un plugin que falla en cualquiera de ellos se
descarta sin más, y el programa sigue con los demás.

1. **Listar.** El programa recorre `PROGDIR:Plugins` y toma los ficheros que
   acaban en `.mlplug` (sin distinguir mayúsculas).
2. **Abrir.** `OpenLibrary("PROGDIR:Plugins/<fichero>", 0)`. Sin número de
   versión de biblioteca: la compatibilidad no se decide aquí.
3. **Pedir la ficha.** Llama a la función 1 de la tabla (`GetInfo`) con
   `MLPlugInfo.Size` ya puesto.
4. **Comprobar la ficha**, por este orden:
   1. `Size` devuelto cubre hasta `Kind` (si no, no es un plugin válido);
   2. `Magic == ML_PLUG_MAGIC` (si no, es otra biblioteca cualquiera);
   3. `ApiMajor == ML_API_MAJOR` (si no, `MLERR_API`: otra generación);
   4. `Kind` es una clase que el programa conoce.
5. **Medir la tabla.** El programa comprueba que `lib_NegSize` de la
   biblioteca cubre las funciones que va a llamar (apartado 4.3).
6. **Anotar.** Guarda el nombre corto, la clase y la prioridad. Hasta aquí el
   plugin **no ha tocado hardware ni ha abierto ninguna otra biblioteca**.
7. **Elegir.** Si las preferencias nombran un plugin (`MLPID_Module*`), se usa
   ese; si no, el de mayor `Priority` de esa clase que sepa hacer lo pedido
   (hardware por delante de software). La capacidad la pregunta la clase:
   `MLV_QueryCodec()`, `MLA_GetCaps()`.
8. **Usar.** `Open…`, las llamadas de la clase, `Close`. Al terminar, el
   programa cierra la biblioteca con `CloseLibrary()`.

Los plugins que no se eligen se cierran al terminar el recorrido: no quedan
cargados sin usarse.

---

## 4. Estabilidad y versiones

### 4.1 Los dos números

```
ML_API_MAJOR   generación de la API       ahora 1
ML_API_MINOR   ampliaciones dentro de ella ahora 6
```

Van en `moonlight/types.h`, y cada plugin escribe en su ficha los que usó al
compilarse (`ApiMajor`, `ApiMinor`). **No tienen relación con** la versión del
programa (`VERSION`), ni con la del plugin como biblioteca (`lib_Version`,
que es cosa de quien lo escribe).

- `MAJOR` solo cambia si algo publicado se rompe. Programa y plugin de
  `MAJOR` distinto no se hablan. No se prevé.
- `MINOR` sube cada vez que la API *añade* algo. Todo lo que añade lleva
  anotado en este documento **«desde 1.n»**.

### 4.2 Qué se puede y qué no se puede hacer

**Nunca** (con `MAJOR` igual):

- cambiar el orden de las funciones de la tabla ni mover una de sitio;
- cambiar los registros o el significado de los argumentos o del resultado
  de una función publicada;
- quitar una función, un campo de una estructura, una etiqueta o un código
  de error;
- cambiar el tamaño, el orden o el tipo de un campo ya publicado;
- cambiar el valor o el significado de una constante ya publicada
  (`MLERR_*`, `MLMK_*`, `MLCODEC_*`, etiquetas…);
- reutilizar un número que alguna vez se publicó, aunque la cosa se haya
  dejado de usar.

**Sí** (y el `MINOR` sube):

- añadir una función de clase **al final** de la tabla de esa clase;
- usar una de las posiciones reservadas de la tabla común (apartado 5);
- añadir un campo **al final** de una estructura que empieza por `Size`;
- añadir una etiqueta con un número nuevo dentro del rango de su clase;
- añadir un código de error con el número siguiente;
- añadir una clase nueva (`MLMK_*` nuevo, su cabecera y su tabla).

Una cosa publicada que ya no se quiera se **marca como obsoleta** en este
documento y sigue funcionando.

### 4.3 Cómo se entienden programa y plugin de distinto `MINOR`

El plugin y el programa pueden ser de `MINOR` distinto, en cualquier sentido:

- **El programa solo usa lo que el plugin tiene.** Antes de llamar a una
  función «desde 1.n», comprueba que `info.ApiMinor >= n` **y** que
  `lib_NegSize` de la biblioteca llega a esa posición. Una tabla más corta
  que la esperada no se llama: sería saltar a donde no hay nada.
- **El programa solo lee lo que la estructura contiene.** Con `ML_HAS_FIELD()`
  sobre el `Size` que devolvió el plugin.
- **El plugin se comporta bien con un programa más antiguo.** Una etiqueta o
  un atributo que no conoce lo ignora o lo rechaza con `MLERR_UNSUPPORTED`
  (apartado 6); nunca falla por no entender algo que un programa futuro le
  pase.
- **Lo que añade una versión nueva es opcional.** Un programa que no lo usa
  funciona igual que antes; un plugin que no lo da sigue siendo válido.

### 4.4 Forma de las estructuras (para que se lean igual con cualquier compilador)

- Cada campo es de 8, 16 o 32 bits, o un conjunto de ellos, alineado a su
  tamaño. Nada de 64 bits, nada de coma flotante, nada de campos de bits.
- Nada de `#pragma pack` ni de atributos de empaquetado.
- Las matrices de caracteres miden un múltiplo de 4 bytes.
- Toda estructura que cruza la API y puede crecer **empieza por `ULONG
  Size`**. Quien la rellena la deja con el tamaño que él conoce; quien la
  lee comprueba con `ML_HAS_FIELD()` antes de tocar un campo.
- Los punteros y los números de 32 bits son del 68k: orden de bytes
  *big endian*.

---

## 5. La tabla de funciones

Toda biblioteca-plugin tiene la misma estructura, sea de la clase que sea:

```
 posición   desplazamiento   contenido
 --------   --------------   ---------------------------------------------
   (1)        _LVO  -30      GetInfo        } las cinco funciones comunes:
   (2)        _LVO  -36      OpenTagList    } iguales en nombre de posición,
   (3)        _LVO  -42      Close          } registros y significado
   (4)        _LVO  -48      GetAttr        } en todas las clases
   (5)        _LVO  -54      SetAttrsTagList}
  (6-16)      _LVO  -60 a -120  reservadas para la tabla común (11)
  (17...)     _LVO -126 en adelante: las funciones propias de la clase
```

Es decir: **lo común ocupa siempre las posiciones 1 a 16** y lo de cada clase
empieza siempre en la 17. Las seis posiciones nuevas de la tabla común que se
quieran en el futuro caben en las once reservadas sin mover ninguna función de
ninguna clase.

Las **posiciones reservadas** (6 a 16) tienen que existir en todo plugin y
**devolver `MLERR_UNSUPPORTED`** en la API 1.0 sin hacer nada más. Así,
llamarlas por error no estropea nada, y una función común nueva «desde 1.n»
que use una de ellas es ya una posición válida para plugins antiguos (que
responden `MLERR_UNSUPPORTED`).

En cada clase los nombres llevan su prefijo (`MLV_`, `MLA_`, `MLI_`,
`MLG_`) para que un programa pueda tener cargados plugins de varias clases a
la vez sin choque de símbolos. La posición, los registros y el significado son
los mismos.

### Las funciones propias de cada clase en la API 1.0

| Posición | Vídeo (`MLV_`) | Audio (`MLA_`) | Entrada (`MLI_`) | Interfaz (`MLG_`) |
|---|---|---|---|---|
| 17 | `QueryCodec` | `GetCaps` | `Poll` | `EditPrefsTagList` |
| 18 | `Submit` | `Play` | `Rumble` | `MessageTagList` |
| 19 | `GetStats` | `GetStats` | | `MainRunTagList` (desde 1.5) |
| 20 | `Service` (desde 1.4) | | | `MainStatusTagList` (desde 1.5) |
| 21 | | | | `MainClose` (desde 1.5) |

Detalle y registros en `sfd/ml<clase>.sfd`; comportamiento, en
[INTERFACES.md](INTERFACES.md).

---

## 6. Las cinco funciones comunes

En el texto, `ML?_` es el prefijo de la clase (`MLV_`, `MLA_`, `MLI_`,
`MLG_`) y `HANDLE` el tipo de estructura de esa clase (`struct MLVideo`,
`struct MLAudio`, `struct MLInput`, `struct MLGui`).

### (1) `LONG ML?_GetInfo(struct MLPlugInfo *info)`  — A0

Rellena la ficha. **Es la única función que se puede llamar nada más abrir la
biblioteca, y la única que no necesita nada más que ella misma.**

- `info->Size` viene puesto por el programa. El plugin rellena los campos que
  caben en ese tamaño y deja en `Size` el tamaño que ha rellenado (nunca más
  del que vino).
- Rellena: `Magic`, `ApiMajor`, `ApiMinor`, `Kind`, `Name`, `Description`,
  `Priority`.
- Devuelve `ML_OK`, o `MLERR_BADPARAM` si `info` es `NULL` o `Size` no llega
  ni al campo `Kind`.
- **No abre hardware ni otras bibliotecas.** Tiene que dar la misma
  respuesta en una máquina a la que le falte todo lo que el plugin necesita.
- Es rápida y no asigna memoria.

### (2) `HANDLE *ML?_OpenTagList(struct TagItem *tags)`  — A0

Abre el plugin para un uso. **Aquí, y solo aquí, el plugin abre las
bibliotecas, dispositivos y hardware que necesita.**

- Las etiquetas obligatorias y opcionales las define cada clase.
- Una etiqueta que el plugin no conoce **se ignora** (es la costumbre de
  `utility.library`): es lo que permite que un programa nuevo hable con un
  plugin antiguo.
- Una etiqueta que conoce pero cuyo valor no vale hace fallar la apertura con
  `MLERR_BADPARAM`.
- Devuelve el manejador, o `NULL` si falla. El motivo se deja en
  `MLPA_ErrorPtr` (`LONG *`) si el programa la dio.
- **Si falla, no deja nada abierto ni reservado.**
- Se pueden abrir **varios** manejadores del mismo plugin a la vez; cada uno
  es independiente. Si un plugin no puede (un hardware único), el segundo
  `Open` falla con `MLERR_NODEVICE` y lo dice en su documentación.

### (3) `VOID ML?_Close(HANDLE *h)`  — A0

Libera todo lo que hizo `Open`, en orden inverso, y espera lo que haga falta
para dejarlo limpio. Admite `NULL`. Después de `Close`, el manejador y todo
puntero que el plugin diera con `GetAttr` dejan de valer.

### (4) `LONG ML?_GetAttr(HANDLE *h, ULONG attr, ULONG *storage)`  — A0, D0, A1

Lee un atributo.

- `h` es el manejador, o `NULL` para un atributo del plugin en sí (ninguno
  definido en la API 1.0).
- El valor se deja en `*storage`: si es un puntero, un `ULONG` con el
  puntero.
- Devuelve `ML_OK`, o `MLERR_UNSUPPORTED` si el plugin no conoce `attr`.
  **Un atributo desconocido no es un error de uso**: es la forma de preguntar
  «¿lo sabes hacer?» sin saber de antemano la respuesta.
- Los números de atributo son etiquetas de la clase (`MLVA_Window`,
  `MLVA_Screen`…) y siguen las reglas de etiquetas (apartado 7.3).

### (5) `LONG ML?_SetAttrsTagList(HANDLE *h, struct TagItem *tags)`  — A0, A1

Cambia atributos con el manejador abierto.

- Etiquetas que no conoce: se ignoran. Etiquetas que conoce pero que no se
  pueden cambiar estando abierto, o con un valor que no vale: **no se
  aplica ninguna** y devuelve `MLERR_BADPARAM` o `MLERR_UNSUPPORTED`.
  Es decir, todo o nada.
- Devuelve `ML_OK` si ha aplicado todas.
- Una clase puede no tener atributos cambiables todavía: la función existe y
  devuelve `MLERR_UNSUPPORTED` a todo hasta que los haya.

---

## 7. Convenciones comunes

### 7.1 Registros y llamadas

Las funciones reciben los argumentos en los registros que dice su SFD y
devuelven el resultado en `D0`. `A6` es la base de la biblioteca; `D0-D1` y
`A0-A1` se pueden destruir; el resto lo conserva la función. Cada
biblioteca-plugin tiene su propia base. Las cabeceras de llamada para vbcc se
generan a partir de los SFD (ver COMPILACION.md); nadie las escribe a mano.

### 7.2 Errores

`0` es correcto y lo que falla es negativo (`MLERR_*` en `types.h`). Las
funciones que devuelven puntero devuelven `NULL` al fallar y dejan el motivo
en `MLPA_ErrorPtr`. Una función **nunca** devuelve un código positivo salvo
que su descripción lo diga (hoy, solo `MLI_Poll()`, que devuelve 1 o 0).

### 7.3 Etiquetas (tags)

Son `TagItem` de `utility.library`.

- Cada clase tiene su base: común `MLPA_Base` (`TAG_USER | 0x4D4C0000`, «ML»),
  vídeo `MLVA_` («MV»), audio `MLAA_` («MA»), entrada `MLIA_` («MI»),
  interfaz `MLGA_` («MG»).
- Dentro de cada una, **1 a 19** son para `Open`, **20 a 99** para
  `GetAttr`/`SetAttrs`, el resto está reservado.
- Una etiqueta común (`MLPA_*`) significa lo mismo en todas las clases; las
  de clase se pueden repetir en otra clase con el mismo nombre y número solo
  si significan exactamente lo mismo.
- Un número publicado no se reutiliza, aunque la etiqueta se retire.

### 7.4 Memoria y punteros

- Todo lo reserva el plugin con `AllocVec()` y lo libera con `FreeVec()`,
  y todo lo libera él mismo en `Close`. Ningún puntero que reciba el plugin
  se libera ni se guarda: **solo vale durante la llamada**, salvo que su
  documentación diga otra cosa. Lo que necesite después, lo copia.
- Los punteros que da `GetAttr` los posee el plugin y valen hasta `Close`.
- Las cadenas son ASCII o ISO-8859-1 terminadas en 0, como en AmigaOS.

### 7.5 Tareas, señales y retrollamadas

- **No hay retrollamadas.** El código del plugin solo corre dentro de las
  llamadas que se le hacen y, si necesita hilo propio, dentro de procesos
  que él crea y que termina antes de volver de `Close`.
- Cuando un plugin tiene algo que entregar (por ejemplo sucesos de entrada)
  **señala a una tarea del programa** (`Signal()`) y el programa lo recoge
  con una llamada (`MLI_Poll()`).
- **Señales:** la máscara de señal que el programa
  da a un plugin (`MLIA_SigMask`, `MLVA_SigMask`: un solo bit) puede ser
  **compartida** con otros plugins y con la cola de vídeo. El plugin solo hace
  `Signal()` sobre ella: no la espera, no la libera y no cuenta con que solo él
  la use; el programa recoge todas las colas en cada vuelta. Las señales que
  un plugin reserve para sí mismo salen de la tarea que lo llama (solo hay 16
  de usuario por tarea): lo que reserve señales de forma pesada debe vivir en
  un proceso propio del plugin.
- Una llamada se hace desde la tarea que abrió el manejador, salvo que la
  clase diga otra cosa (hoy: vídeo, `Submit` puede llamarse desde otra tarea
  mientras siempre sea la misma).
- Ninguna llamada espera indefinidamente, salvo las bloqueantes de la clase
  de interfaz, que lo dicen.

### 7.6 Dependencias

Un plugin depende de otras bibliotecas (`videocodec.library`, `ahi.device`,
`muimaster.library`…) y las abre con `OpenLibrary()` dentro de su `Open`, no
antes. Las declara en su documentación, y el programa las ve por el fallo de
`Open` (`MLERR_NODEVICE`). Un plugin **nunca** lleva dentro una copia de otra
biblioteca.

### 7.5 Cuándo un plugin lleva un proceso propio, y cómo sale (27.11.2026)

Es una convención de implementación, no un cambio de la API: la tabla de funciones es la misma lleve el plugin proceso propio o no.
La razón y las medidas están en.

**Cuándo.** Solo si el plugin cumple alguna de estas: se bloquea esperando algo externo, tiene trabajo asíncrono propio o gasta
muchas señales. Nunca si necesitaría un despertar por cada elemento en una ruta sensible a la latencia. Hoy ningún plugin lo lleva
(decidido 27.11.2026: `gip` sigue como biblioteca, igual que `lowlevel`; la receta queda validada para cuando haga falta).

**Quién lo crea.** El plugin, dentro de su `Open`, con `CreateNewProc` y `NP_Entry` apuntando a su propio código. Lo declara con
`MLPA_Threading`/`MLPA_SigUsed`; el programa no crea nada por él. El proceso se para y se espera **dentro de `Close`**: cuando
`Close` vuelve, el hijo ya no ejecuta código del plugin.

**Receta de salida del hijo (validada el 27.11.2026, exec 47.115 en Emu68):**

1. El hijo guarda en variables locales todo lo que necesita después del aviso final (tarea del padre, máscara) y **no toca datos del
   plugin ni de la estructura del padre** tras él.
2. `Forbid()` **sin `Permit()`**, `Signal(padre, máscaraFinal)` y `return`. El padre no corre hasta que el hijo sale de nuestro código.
3. El padre espera solo esa máscara (`Wait`), libera su señal y la estructura, y solo entonces cierra la biblioteca.
4. El nombre del proceso (`NP_Name`) identifica al plugin y al modo, para que un guru diga de quién es.
5. `Init` no hace nada que espere (se ejecuta en el proceso `ramlib`); todo lo demás va en `Open`.

**Qué se probó.** 6000 ciclos con el padre cerrando la biblioteca y haciendo flush **sin esperar al hijo**, con la memoria liberada
rellena de `0xFFFF` y el hijo ejecutando milisegundos de código tras el aviso: sin fallos, en prioridades -5, 0 y +5 del hijo.
El mismo caso **sin** `Forbid` (control) dio guru (`8100 0005`, corrupción de memoria) en la primera celda: la prueba es sensible.
También: el avail flush descarga y recarga la biblioteca en el 100 % de los ciclos y no hay fuga de señales.

**Qué no se probó.** Otras versiones de AmigaOS (solo 3.2 con Emu68), otras prioridades, otra carga. Es un idioma que depende de que dos.library
rompa el `Forbid` con su propio código al cerrar el proceso: si una versión no lo hiciera, el padre esperaría de más, no fallaría.

### 7.6 Dependencias entre plugins

| N.º | Regla |
|---|---|
| R1 | Un plugin **nunca abre a otro plugin** ni llama a código del programa. Todo lo compartido está en la tabla y en las cabeceras públicas. |
| R2 | El código común entre plugins de una clase es **fuente compilada en cada uno**. Corregirlo exige recompilar esos plugins, no el programa. |
| R3 | Toda estructura que cruza la frontera **empieza por su `Size`** o viaja como lista de etiquetas, y solo crece por el final. |
| R4 | Si dos o más plugins necesitan **el mismo código en tiempo de ejecución**, se hace una `.library` versionada y se abre con `OpenLibrary`. Hoy no hay caso. |

No hay herencia entre plugins (BOOPSI lo hace con superclases; aquí obligaría a que un plugin abra a otro).

---

## 8. Lista de comprobación de un plugin

Un plugin cumple la API si:

1. Es una biblioteca de AmigaOS que se abre con `OpenLibrary()` desde un
   fichero `.mlplug` y no lleva nada enlazado estáticamente de más.
2. Su tabla tiene las cinco funciones comunes en las posiciones 1 a 5, las
   once reservadas en 6 a 16 devolviendo `MLERR_UNSUPPORTED`, y las de su
   clase desde la 17, tal como las define su SFD.
3. `GetInfo` funciona sin hardware, rellena la ficha completa y
   `Magic == ML_PLUG_MAGIC`.
4. `OpenTagList` ignora etiquetas desconocidas y, si falla, no deja nada
   abierto.
5. `Close` libera todo y admite `NULL`.
6. No usa retrollamadas, ni deja hilos vivos tras `Close`.
7. Sus estructuras públicas empiezan por `Size` y cumplen el apartado 4.4.
8. Lleva `$VER:` con `ML_VERSTAG("nombre")` y el nombre del fichero coincide
   con el de su `Resident`.

El programa tiene que comprobar estas condiciones **solo en lo que le afecta**
(la ficha, el `MAJOR`, el tamaño de la tabla); del resto responde el plugin.

---

## 9. Cómo se añade algo a la API

| Quiero… | Qué se hace | `MINOR` |
|---|---|---|
| una función nueva en una clase | se añade **al final** de su SFD y se documenta «desde 1.n» | sube |
| una función común a todas las clases | usa la primera posición reservada libre (6…16) en los **cuatro** SFD | sube |
| un campo nuevo en una estructura | al final, con `Size` mayor | sube |
| una etiqueta o un atributo | número nuevo en el rango de su clase | sube |
| un código de error | el número negativo siguiente | sube |
| una clase nueva | `MLMK_*` nuevo, cabecera, SFD con las cinco comunes, reservadas y las suyas | sube |
| cambiar algo ya publicado | **no se puede.** Se añade lo nuevo y se marca lo viejo como obsoleto | — |

Cada cambio se apunta en el historial (apartado 10) con su versión de la API,
la versión del proyecto en que apareció y la razón.

---

## 10. Congelación e historial

### 10.1 Estado actual

La **API 1.0 está propuesta y todavía no congelada**. Se congela cuando
exista, de cada clase, un plugin real que la cumple y un programa que lo
ejercita sin haber hecho falta tocar nada (etapas C, D, E1 y F de la
). Mientras no esté congelada:

- un cambio solo se hace en una versión nueva del proyecto y se apunta aquí
  como «corrección antes de congelar»;
- se revisa **toda** la API a la vez y no pieza a pieza, para que no se
  queden restos de un diseño anterior;
- ninguna versión del programa los cambia de pasada.

Cuando se congele, esta frase se sustituye por la fecha y la versión del
proyecto, y desde entonces rigen del todo los apartados 1 y 4.

### 10.2 Historial

| API | Proyecto | Qué cambia |
|---|---|---|
| ABI 0 (borrador) | 0.1 a 0.1.4 | Primera idea: cuatro extensiones (`.mlvideo`, `.mlaudio`, `.mlinput`, `.mlgui`), cajón `PROGDIR:libs/Moonlight` o `LIBS:Moonlight`, tablas de cada clase distintas entre sí. Abandonada. |
| **1.0** | 0.1.5 | **Primera definición formal.** Una extensión (`.mlplug`) y un cajón (`PROGDIR:Plugins`). Ficha con firma y versión de API (`MLPlugInfo`). Tabla común de cinco funciones en las posiciones 1 a 5, once reservadas y la clase desde la 17. `GetAttr`/`SetAttrsTagList` en las cuatro clases, `Open`/`Close` también en la de interfaz. Rangos de etiquetas, etiqueta común `MLPA_ErrorPtr`. Código `MLERR_ABI` renombrado `MLERR_API`. Reglas de estabilidad (apartado 4). |
| **1.16** | 0.1.131 (sin compilar con vbcc ni probar) | Clase GUI: `MLGuiMain` gana, **al final**, `ThumbPath[300]` (ruta del PNG de la carátula de la aplicación elegida; vacío = no hay); acciones `MLGX_AppSel` (8) y `MLGX_Art` (9). Sin posiciones nuevas en la tabla. Un `mui.mlplug` 1.5 a 1.15 ignora lo nuevo; uno 1.16 con un programa anterior (`Size` menor) no crea la zona ni el botón. |
| **1.17** | 0.1.137 (sin compilar con vbcc ni probar) | Clase GUI: `MLGuiMain` gana, **al final**, `AppThumb[32][300]` (ruta del PNG o `default.png` de cada aplicación) y `AppId[32]` (id de cada aplicación; el plugin lo compara con `ServerGame[]` para marcar «EN MARCHA» y rotular Iniciar/Reanudar). `MLGX_AppSel` ya no se devuelve (la aplicación elegida se lee de `AppSel` al volver). Un `mui.mlplug` 1.17 con un programa anterior (`Size` menor) muestra las fichas sin carátula ni marca. |
| **1.15** | 0.1.121 (sin compilar con vbcc ni probar) | Clase GUI: `MLGuiMain` gana, **al final**, `ServerState[]`, `ServerPaired[]` y `ServerGame[]` (estado de cada servidor para dibujar la lista); acciones `MLGX_Find` (6) y `MLGX_Select` (7); etiqueta `MLGA_StartAction` de `MLG_MainRunTagList` (acción que el plugin devuelve nada más abrir la ventana). El plugin acepta `Size >= offsetof(struct MLGuiMain, ServerState)`; un plugin 1.5 a 1.14 ignora lo nuevo y el programa no pide Buscar. |
| **1.14** | 0.1.110 (sin compilar con vbcc ni probar) | Clase interfaz: `MLPrefDesc` gana, **al final**, `Flags` (`MLPF_PluginList`, `MLPF_AllowOff`) y `PluginKind` (clase `MLMK_*`) para las preferencias `module.*`: la interfaz las dibuja como selector con los plugins encontrados (`Suggestions`, ahora rellenadas por el programa) y no como texto libre. Los valores `auto` y `off` sustituyen al texto vacío. Un plugin de interfaz anterior sigue valiendo: ve un texto normal. Ver `PREFERENCIAS.md` 4b. |
| **1.13** | 0.1.109 (sin compilar con vbcc ni probar) | Clase nueva **`MLMK_Pad` = 5** para los plugins de mandos (`gip`, `lowlevel`): misma tabla de 18 posiciones, mismas funciones y etiquetas que la clase entrada (`input_plugin.h`), pero **clase aparte**. Motivo: con `module.input` vacío el programa elige "el de mayor prioridad" de su clase, y un plugin de mandos podía salir elegido como teclado y ratón. `intuition` sigue en `MLMK_Input`. Un plugin de mandos hecho con la 1.12 (clase 3) ya no lo encuentra el programa como plugin de mandos: hay que recompilarlo. |
| **1.12** | 0.1.101 (sin compilar con vbcc ni probar) | Clase entrada: nueva etiqueta consultable `MLIA_Diag` (`MLIA_Base + 7`, `ULONG` = puntero a texto ASCII de diagnóstico, solo para pruebas; `MLERR_UNSUPPORTED` si el plugin no la tiene). Nada se renumera. |
| **1.11** | 0.1.97 (sin compilar con vbcc ni probar) | Clase entrada, para plugins de **mandos**: `MLIA_Window` deja de ser obligatoria si el plugin solo entrega mandos; nuevas etiquetas consultables con `MLI_GetAttr`: `MLIA_PadCount` (`MLIA_Base + 5`, `ULONG`, mandos presentes al abrir) y `MLIA_PollMs` (`MLIA_Base + 6`, `ULONG`, cada cuántos ms hay que llamar a `Poll`; 0 = el plugin avisa por señal). Un plugin que no las conoce devuelve `MLERR_UNSUPPORTED` y el programa lo trata como «0 mandos / por señal». Un plugin de mandos entrega `MLIT_PadArrival` por cada mando presente en los primeros `Poll` y `MLIT_Pad` solo cuando cambia el estado. |
| **1.10** | 0.1.94 (sin compilar con vbcc ni probar) | Clase vídeo: función `MLV_Pulse(video)` (posición 21, LVO -150): el programa la llama una vez por refresco de la pantalla; etiqueta `MLVA_Pacing` (`MLVA_Base + 11`, `BOOL`, por omisión `FALSE`) en `MLV_OpenTagList`, consultable con `MLV_GetAttr` y apagable con `MLV_SetAttrsTagList` (única extensión de `SetAttrs`). Con ella el plugin presenta como mucho una imagen por refresco. `MLVideoStats` gana `PacedDeferred`, `PacedWaitSumUs`, `PacedWaitMaxUs`, `PacedDropped`. Un plugin anterior no tiene `Pulse`: el programa no la pide. |
| **1.9** | 0.1.89 (sin compilar con vbcc ni probar) | Clase vídeo: etiqueta `MLVA_LowLatency` (`MLVA_Base + 10`, `BOOL`, por omisión `FALSE`) en `MLV_OpenTagList`: el programa garantiza un flujo sin B-frames y el plugin reduce al mínimo la cola del decodificador (`videocodec.mlplug`: `VCA_Framed` con marcas de fotograma y SPS reescrito con `max_num_reorder_frames 0`). Un plugin anterior la ignora y sigue como siempre, así que el programa **no exige** `ApiMinor >= 9`: avisa y sigue. No cambia ninguna tabla ni estructura. |
| **1.8** | 0.1.85 (sin compilar con vbcc ni probar) | Clase vídeo: `struct MLVideoStats` crece por el final con `InflightSum` e `InflightMax` (fotogramas entrados en el decodificador y aún sin salir, anotados cada vez que sale una imagen; media = `InflightSum / DecodeCount`). Misma regla que 1.7: copia hasta el `Size` pedido, el programa pone a cero la estructura y exige `ApiMinor >= 8`. No cambia ninguna tabla ni etiqueta. `MLPLUGOPT` (opciones de prueba de `videocodec.mlplug`) **no es API**: |
| **1.7** | 0.1.84 (sin compilar con vbcc ni probar) | Clase vídeo: `struct MLVideoStats` crece por el final con `DecodeCount`, `DecodeSumUs`, `DecodeMaxUs`, `PresentSumUs` y `PresentMaxUs` (tiempos en µs: de entrar el fotograma en `MLV_Submit` a salir del decodificador, y de mostrar la parte). `MLV_GetStats` ya copiaba hasta el `Size` pedido: un programa viejo con un plugin nuevo (o al revés) sigue valiendo. El programa pone a cero la estructura y exige `ApiMinor >= 7` para fiarse de los campos. No cambia ninguna tabla. |
| **1.6** | 0.1.73 (sin compilar con vbcc ni probar) | Clase vídeo: etiqueta `MLVA_Depth` (`MLVA_Base + 9`, `ULONG`, 16 o 32, por omisión 16) en `MLV_OpenTagList`: bits por píxel de la pantalla propia. Con 32, `videocodec.mlplug` busca un modo de 32 bits, lee su formato (`RGBFB_R8G8B8A8` → `VCF_RGBA32`, que sale del decodificador en una pasada; `RGBFB_B8G8R8A8` → `VCF_BGRA32`, que pasa por el convertidor) y rechaza ARGB y ABGR con `MLERR_UNSUPPORTED`. Otro valor: `MLERR_BADPARAM`. Un plugin 1.5 ignora la etiqueta y abriría 16 bits sin avisar, así que el programa **exige `ApiMinor >= 6`** cuando se pide 32. No cambia ninguna tabla. |
| **1.27** | 0.1.298 (sin compilar con vbcc ni probar) | Clase interfaz: etiqueta `MLGA_NoticeLine` (`MLGA_Base + 12`, `STRPTR`) en `MLG_MainStatusTagList`: segunda línea que cambia (el contador del emparejamiento) en la ventana de `MLGA_Notice`, que ahora lleva un botón Cancelar. Acción nueva `MLGX_Cancel` (15): la devuelve `MLG_MainStatusTagList` si se pulsó Cancelar o se cerró esa ventana. Un plugin 1.26 no tiene ni línea ni botón (el programa comprueba `ApiMinor >= 27`). |
| **1.28** | 0.1.300 (sin compilar con vbcc ni probar) | Clase interfaz: acción nueva `MLGX_Deps` (16), que devuelve `MLG_MainStatusTagList` / `MLG_MainRun` cuando el usuario elige *Buscar dependencias…* en el menú Proyecto, y etiqueta `MLGA_Deps` (`MLGA_Base + 13`, `const struct MLGuiDeps *`) en `MLG_MainStatusTagList`: el informe que el plugin dibuja en una ventana propia con marcos, barra de desplazamiento y botón Cerrar. El plugin COPIA el informe (el programa lo reutiliza). Estructuras `MLGuiDep` / `MLGuiDeps` y constantes `MLG_DEP_*` en `gui_plugin.h`. Un plugin 1.27 no tiene el menú (el programa comprueba `ApiMinor >= 28`). |
| **1.32** | 0.4.2 (sin compilar con vbcc ni probar) | Clase audio: etiqueta `MLAA_SwapChannels` (`MLAA_Base + 12`, `BOOL`, por omisión `FALSE`) en `MLA_OpenTagList`: solo `ahi.mlplug` la lee e intercambia el canal izquierdo y el derecho al copiar cada paquete al bloque (`AHI_Write`); los demás plugins de audio la ignoran, como el resto de etiquetas que no son para ellos. Preferencia `audio.ahiswap`. No cambia ninguna tabla ni estructura. |
| **1.33** | 0.4.7 (sin compilar con vbcc ni probar) | Clase interfaz: etiqueta `MLGA_ScreenName` (`MLGA_Base + 16`, `UBYTE *`, salida) en `MLG_MainStatusTagList`, con `MLG_SCREENNAME` (140) bytes: el plugin escribe el nombre de la pantalla publica en la que esta ahora la ventana principal, o `""` si no esta abierta o su pantalla no es publica (MUI: `MUIA_Window_Screen`; ReAction: `Window.WScreen`; el nombre, con `NextPubScreen()` + `LockPubScreen()`, sin `LockPubScreenList()`, que el autodoc reserva al Public Screen Manager). El programa la pide al abrir el editor de preferencias (la pasa como `MLGA_PubScreen`) y al empezar la sesion de video en ventana (`MLVA_PubScreen`, que ya existia). Un plugin anterior la ignora. No cambia ninguna tabla ni estructura. Parametro nuevo `ML_StreamParams.PubScreen`. |
| **1.34** | 0.4.8 (sin compilar con vbcc ni probar) | Clase interfaz: codigo de retorno nuevo `MLGX_ScreenChanged` (18) de `MLG_MainStatusTagList` en modo sesion, una vez: la ventana principal se (re)abrio (MUI: `MUIM_Notify` sobre `MUIA_Window_Open` con `MUIM_Application_ReturnID`) y puede estar en otra pantalla; el programa lo comprueba con `MLGA_ScreenName` (1.33). Desconectar tiene prioridad. ReAction no lo devuelve. Clase video: `MLVA_PubScreen` tambien en `MLV_SetAttrsTagList`: pasa la ventana a esa pantalla publica sin parar la sesion del decodificador (se abre la ventana nueva y se cierra la vieja; solo si el interior, y por tanto OutW x OutH, queda igual; si no, o si la pantalla no existe, no se mueve y devuelve un `MLERR_*`). El programa comprueba `ApiMinor >= 34`, cierra antes el plugin de entrada y lo vuelve a abrir con `MLVA_Window`. Un plugin anterior no cambia nada: la ventana se queda donde esta. No cambia ninguna tabla ni estructura. |
| **1.31** | 0.3.10 (sin compilar con vbcc ni probar) | Clase entrada/mandos: función **opcional** `MLI_RumbleTriggers` en la posición 19 (-138; `A0,D0,D1,D2`: pad, gatillo izquierdo y derecho, 0 a 65535). Un plugin con la tabla de 18 posiciones no la tiene: el programa comprueba `ApiMinor >= 31` y `lib_NegSize >= (4 + 19) * 6` antes de llamar, y declara `LI_CCAP_TRIGGER_RUMBLE` al llegar el mando solo si la tiene. Hoy solo `gip.mlplug`. |
| **1.30** | 0.3.2 (sin compilar con vbcc ni probar) | **Contrato común de todas las clases** (`docs/SISTEMA_PLUGINS.md`): etiquetas comunes opcionales `MLPA_SigUsed` (`MLPA_Base + 2`, consultable, señales que el plugin reserva en la tarea que llama a `Open`), `MLPA_Threading` (`+ 3`, consultable, `MLPT_OPENER`/`FIXED`/`PER_TASK`/`ANY`), `MLPA_TaskPri` (`+ 4`) y `MLPA_TaskStack` (`+ 5`) en la apertura (la prioridad y la pila que propone el programa para los procesos del plugin), `MLPA_TaskInfo` (`+ 6`, consultable, texto para el registro), `MLPA_Health` (`+ 7`, consultable, `MLPH_OK`/`DEGRADED`/`DOWN`) y `MLPA_HealthText` (`+ 8`). Un plugin que no las conoce las ignora o responde `MLERR_UNSUPPORTED`; el programa comprueba `ApiMinor >= 30`. No cambia ninguna tabla ni estructura. Cargador: `PLG_OpenAll` (abre todos los válidos de una clase por orden de prioridad para que `OpenTagList` decida cuál se queda); `PLG_Open` no cambia. |
| **1.29** | 0.3.1 (sin compilar con vbcc ni probar) | Clase vídeo: etiqueta `MLVA_WarnText` (`MLVA_Base + 26`, `STRPTR`) en `MLV_SetAttrsTagList`: el aviso de «mala conexión» que el plugin pinta en rojo, una línea, abajo a la izquierda de cada imagen (aunque las estadísticas estén apagadas); `NULL` o `""` lo quita; se manda solo desde la tarea que abrió el flujo. Clase interfaz: etiqueta `MLGA_NoticeButton` (`MLGA_Base + 14`, `STRPTR`) en `MLG_MainStatusTagList`, junto a `MLGA_Notice`: la ventana es un aviso informativo con solo ese botón, sin contador, que se cierra por sí sola y no devuelve `MLGX_Cancel`. Un plugin anterior las ignora (el programa comprueba `ApiMinor >= 29`). |
| **1.26** | 0.1.297 (sin compilar con vbcc ni probar) | Clase interfaz: etiqueta `MLGA_Notice` (`MLGA_Base + 11`, `STRPTR`) en `MLG_MainStatusTagList`: un texto abre una ventana propia que no bloquea (o cambia su texto) y `""` la cierra. La usa el emparejamiento para dejar el PIN a la vista mientras se espera a Sunshine. Un plugin anterior la ignora (el programa comprueba `ApiMinor >= 26`). |
| **1.24** | 0.1.243 (sin compilar con vbcc ni probar) | Clase vídeo: etiqueta `MLVA_StatusRefText` (`MLVA_Base + 25`, `STRPTR`) en `MLV_SetAttrsTagList`: los textos más largos del cuadro de estado (líneas separadas por `\n`), que el plugin copia (hasta 1000 bytes) para fijar el tamaño del cuadro; se manda una vez, antes del primer `MLVA_StatusText`. Un plugin anterior la ignora y usa sus textos de referencia en español. |
| **1.23** | 0.1.227 (sin compilar con vbcc ni probar) | Clase vídeo: etiqueta `MLVA_OverlayText` (`MLVA_Base + 24`, `STRPTR`) en `MLV_SetAttrsTagList`: texto de estadísticas que el plugin pinta en cada imagen mostrada; `struct MLVideoStats` crece por el final con `OverlayCount`, `OverlaySumUs` y `OverlayMaxUs`. Un plugin anterior la ignora. |
| **1.22** | 0.1.226 (sin compilar con vbcc ni probar) | Clase vídeo: etiqueta `MLVA_StatusText` (`MLVA_Base + 23`, `STRPTR`) en `MLV_SetAttrsTagList`: texto de estado (líneas separadas por `\n`) que el plugin dibuja en un cuadro centrado de su pantalla o ventana mientras llega el primer fotograma. Un plugin anterior la ignora. 1.21: sin cambios de API de plugins de vídeo (`MLGM_Ask` y el selector Modo son de la clase interfaz). |
| **1.20** | 0.1.182 (sin compilar con vbcc ni probar) | Clase entrada: etiqueta `MLIA_ClickToGrab` (`MLIA_Base + 5`, `BOOL`) en `MLI_OpenTagList`: el ratón se captura al pulsar dentro de la ventana y se suelta con Ctrl+Alt+Mayus+R o al perder el activo. Sin posiciones nuevas. Un plugin 1.5 a 1.19 la ignora (queda capturado desde el principio). |
| **1.19** | 0.1.165 (sin compilar con vbcc ni probar) | Clase interfaz: `MLGuiMain` gana, **al final**, `QuickOn`, `QuickCount[5]`, `QuickSel[5]` y `QuickLabel[5][12][32]` (la zona de preferencias rápidas); acciones `MLGX_QuickUse` (11) y `MLGX_QuickSave` (12). Sin posiciones nuevas. Un plugin 1.5 a 1.18 lo ignora; uno 1.19 con un programa antiguo (`Size` menor) no dibuja la zona. |
| **1.18** | 0.1.162 (sin compilar con vbcc ni probar) | Clase interfaz: `MLG_MainStatusTagList` gana las etiquetas `MLGA_Session` y `MLGA_SigMaskPtr` y, en modo sesión, devuelve `MLGX_Stop` (10) al pulsar «Desconectar». No cambia ninguna tabla. El programa lo usa solo con `ApiMinor >= 18`. |
| **1.5** | 0.1.70 (sin compilar con vbcc ni probar) | Clase interfaz: `MLG_MainRunTagList` (19), `MLG_MainStatusTagList` (20) y `MLG_MainClose` (21): la ventana principal. Estructura nueva `MLGuiMain` (con `MLGuiServer`), acciones `MLGX_*`, estado `MLGP_*`, etiquetas `MLGA_Status` y `MLGA_Busy`. `min_positions` de la clase sigue en 18: un sabor 1.4 vale para el editor de preferencias, y el programa solo ofrece la ventana principal si `ApiMinor >= 5` y la tabla llega a la posición 21. |
| **1.4** | 0.1.59 (compilada y probada desde la 0.1.60) | `MLV_Service` (vídeo, posición 20): el programa la llama cuando salta la señal del plugin o vence el plazo que este devolvió, para que recoja y muestre al momento lo que el decodificador haya terminado; atributo `MLVA_SigMask` (la máscara de señal del plugin de vídeo). Un plugin 1.3 no las tiene: el programa lo detecta con `ApiMinor` y trabaja como antes. |
| 1.3 (sin cambios) | 0.1.23 | Sin cambios (paula.mlplug con bloques de 60 ms). |
| 1.3 (sin cambios) | 0.1.22 | Sin cambios (paula.mlplug usa BeginIO en vez de SendIO). |
| 1.3 (sin cambios) | 0.1.24 | Sin cambios. Aclaraciones de la clase de entrada: `MLIA_SigMask` lleva un solo bit, `MLInputKey.Code` es el VK de Windows sin el prefijo `0x80`, `MLIA_Window` no puede tener ya `UserPort`; un plugin de entrada tiene al menos 18 posiciones. Primer plugin de entrada: `intuition.mlplug`. |
| **1.3** | 0.1.14 | `MLAA_TestTone` (audio, diagnóstico): sustituye el sonido por un tono de 440 Hz; se da con `SetAttrsTagList`. Un plugin anterior lo ignora. |
| **1.2** | 0.1.13 | `MLAudioStats` crece al final con cinco contadores de diagnostico (`PeakLevel`, `BlocksSent`, `BlocksDone`, `BlocksFailed`, `LastIoError`). Como la estructura lleva `Size`, quien lleva la 1.0 o la 1.1 sigue valiendo: el plugin solo rellena lo que cabe. |
| **1.1** | 0.1.11 | **Primera ampliación.** `MLVFT_Flush` (valor 2 de `MLVideoUnit.FrameType`): el programa avisa del fin del flujo para que el plugin de vídeo saque lo que el decodificador retiene. Nada se renumera ni cambia de significado: un plugin 1.0 sigue valiendo, y si recibe un `FrameType` que no conoce lo trata como un fotograma delta sin trozos (solo atender). Además primeros plugins de la clase audio: `ahi.mlplug` y `paula.mlplug`. |
| 1.0 (sin cambios) | 0.1.9 | Sin cambios. Medicion por fases dentro de videocodec.mlplug. |
| 1.0 (sin cambios) | 0.1.8 | La API no se toca. Primer plugin real de la clase vídeo: `videocodec.mlplug`. |
| 1.0 (sin cambios) | 0.1.7 | La API no se toca. Se añaden herramientas de construcción: `plugdef.h` (escribir un plugin), `plugin_calls.h` (llamarlo) y `plugins/common/`. Primer plugin real de la clase interfaz: `mui.mlplug`. |

## Excepción documentada a la regla 12 (aceptada por el usuario el 18.11.2026)

Los plugins no tocan hardware ni crean tareas o callbacks. Única excepción: `gip.mlplug` debe dar a `neptune.library` un `struct Hook` (`ABA_ReleaseHook`, obligatorio en
`psdClaimAppBindingA`) que la propia tarea de Neptune llama al desenchufar el mando. Ese hook **solo escribe un indicador** (`Gone = 1`); abortar pipes, liberarlos y avisar de la
baja lo hace `Poll`, en la tarea del programa. Ningún otro plugin tiene permiso para esto.
