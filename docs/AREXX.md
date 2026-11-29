# Puerto ARexx (0.1.257, sin compilar ni probar)

El puerto es del programa (`src/rexx.c`, `src/rexx.h`), no del plugin de
interfaz: vale igual con MUI y con ReAction, y si `module.gui` cambia la interfaz al vuelo el puerto sigue abierto, con
el mismo nombre.

## Nombre

`MOONLIGHT.1`; si ya existe, `MOONLIGHT.2`, y así hasta `MOONLIGHT.99`. Lo hace `MLRexx_Open()` con `FindPort()` y
`AddPort()` bajo `Forbid()`, a mano y no con `CreateRexxHostPort()` (rexxsyslib V45, AmigaOS 3.2): sale el mismo
nombre que daría esa función y no depende de la versión del sistema. Con `PORT=NOMBRE` (argumento o tipo de herramienta)
el nombre es ese, en mayúsculas y sin número; si ya está en uso, el puerto no se abre y el programa sigue sin él.
No se comprueba si el puerto de otra instancia responde: dos instancias de Moonlight no streamean a la vez, y una
colgada solo deja su número ocupado.

`rexxsyslib.library` es del sistema; para abrir el puerto no hace falta que RexxMast esté en marcha. Sin la librería
el programa sigue sin puerto.

## Quién atiende el puerto

- **Ventana principal abierta.** `MLG_MainRunTagList()` no volvía hasta que el usuario pulsaba algo. Desde la API 1.25
  el programa pasa `MLGA_ExtraSigMask` (la señal del puerto) y los plugins la esperan junto a las de su ventana
  (`mui_main.c`, `ra_main.c`); al saltar, la llamada vuelve con `MLGX_Signal` sin tocar nada de lo elegido. `gui_main.c`
  atiende el puerto y vuelve a llamar. Un plugin de API anterior a 1.25 ignora la etiqueta: el programa no abre el
  puerto con él (y lo cierra si la interfaz cambia a uno así).
- **Durante la sesión.** `session_poll()` suma la señal del puerto a la máscara que ya devolvía y atiende las órdenes
  cada vez que despierta.
- **No se atiende** mientras el programa empareja, busca servidores, abre la conexión o tiene abierto el editor de
  preferencias: son trabajos que no devuelven el control al bucle. Un script que mande una orden entonces espera.

## Órdenes

| Orden | Resultado (RESULT) |
|---|---|
| `VERSION` | el número de versión |
| `STATE` | `IDLE` o `STREAMING` |
| `STATE MODE` / `SERVER` / `APP` | `WINDOW` o `FULLSCREEN`; el nombre del servidor o de la app elegidos |
| `LIST SERVERS` / `LIST APPS` | cuántos hay |
| `LIST SERVERS n` / `LIST APPS n` | el nombre número n (desde 1); fuera de rango, RC 5 |
| `STATS` | fotogramas por segundo que se ven (RC 5 sin sesión) |
| `STATS WIDTH\|HEIGHT\|FPS\|RECV\|DECODED\|SHOWN\|KBPS\|LOSS\|HOST\|RTT\|CPU` | ese dato (RC 5 sin sesión) |
| `START [SERVER n] [APP n] [WIDTH n] [HEIGHT n] [FPS n] [DEPTH n] [WINDOW\|FULLSCREEN]` | nada; contesta al aceptar |
| `STOP` | nada |
| `QUIT` | nada |

- `SERVER` y `APP` aceptan el nombre (sin distinguir mayúsculas) o el número de la lista desde 1. `APP` se busca en la
  lista cargada del servidor elegido en ese momento.
- `START` no espera a que acabe la sesión: contesta RC 0 al aceptarla y el bucle hace lo mismo que el botón Conectar
  (`MLGX_Connect`). Sus opciones se escriben en las preferencias en memoria (`video.width`, `video.height`, `video.fps`,
  `video.depth`, `video.windowed`) y valen hasta que se cambien, como la zona de preferencias rápidas; no se guardan en
  ENV: ni en ENVARC:.
- `STOP` y `QUIT` durante la sesión la cortan (`QUIT` además termina el programa). `QUIT` con la ventana abierta sale.
- Cada orden da **un solo dato** en el RESULT, igual con cualquier `rexxsyslib.library` (36 de AmigaOS 3.1 o 45 de 3.2). No hay `STEM` ni `VAR` (0.1.296): ponerlas necesita funciones de la V45 y no hay otra forma documentada válida en la 36. Para varios datos, un script pide uno por orden: `address 'MOONLIGHT.1' 'STATS RTT'; rtt = result`.
- `STATS` (0.1.278): `ML_StreamSnapshot()` de `session.c` da las medias desde la llamada anterior (la primera, desde que se abrió la pantalla; con menos de 200 ms repite la última): `WIDTH HEIGHT FPS` (pedidos), `RECV DECODED SHOWN` (fps), `KBPS`, `LOSS` (%), `HOST` (ms del servidor), `RTT` (ms), `CPU` (libre, %); una cifra sin dato sale -1. Solo se calcula cuando alguien la pide, así que no cuesta nada el resto del tiempo; RTT y CPU libre salen del latido de cada segundo. Sin sesión, RC 5.
- Códigos: 0 bien; 5 no se puede ahora (STOP sin sesión, START con una en marcha, nombre que no está); 10 orden que no
  se entiende; 20 sin memoria.

## Pendiente

- Estadísticas con la ventana principal (ahora `STATS` solo vale con sesión) y el estado de cada servidor.
- Atender el puerto también en `STREAM` desde la línea de órdenes (sin ventana).
- Que `START` espere (RC al acabar la sesión) con un argumento tipo `WAIT`.
- Que el editor de preferencias atienda el puerto.

## De dónde sale cada cosa (0.1.288)

Solo se usa lo que está en la documentación disponible (NDK 3.2, el libro de ARexx y vbcc.pdf). Lo propio de Moonlight (los nombres de las órdenes, `ALL`, los textos) es diseño, no API del sistema.

| Qué hace `rexx.c` | Dónde está documentado |
|---|---|
| Puerto: buscar el nombre y añadir el puerto bajo `Forbid()`/`Permit()`, sin pisar uno existente | *Amiga Programmer's Guide to ARexx*, cap. 7, "Registering a unique ARexx port" (listado 6); `exec.doc` del NDK 3.2: `CreateMsgPort`, `AddPort`, `FindPort`, `RemPort` |
| Nombre `BASE.n` (MOONLIGHT.1, .2...) | `rexxsyslib.doc`, `CreateRexxHostPort` (V45: nombre base, punto y número); el libro, cap. 7 (nombre en mayúsculas, un puerto por copia). Se hace a mano para que valga en 3.1 |
| Abrir `rexxsyslib.library` | `rexx/rxslib.h` (`RXSNAME`) |
| Leer la orden: `rm_Action & RXCODEMASK == RXCOMM`, orden en `rm_Args[0]`, mayúsculas o minúsculas | libro, cap. 7, "Receiving ARexx Messages" y resumen |
| `IsRexxMsg()` para saber si el mensaje sale de ARexx | `rexxsyslib.doc` (`IsRexxMsg`) |
| RC 0, 5 (`RC_WARN`), 10 (`RC_ERROR`), 20 (`RC_FATAL`) en `rm_Result1` | `rexx/errors.h` del NDK 3.2; libro, cap. 7, "Sending Results" |
| RESULT: `CreateArgstring()` en `rm_Result2` solo con `RXFF_RESULT` y RC 0; si no, `rm_Result2` = 0 | libro, cap. 7, "Sending Results" (las dos condiciones); `rexxsyslib.doc` (`CreateArgstring`) |
| Contestar con `ReplyMsg()` | libro, cap. 7, resumen |
| Un dato por orden, sin variables (igual en rexxsyslib 36 y 45) | libro, cap. 7, "Sending Results"; `SetRexxVarFromMsg()` es solo V45 (`rexxsyslib.doc`) y el RVI del libro (cap. 8) colgó la máquina en la 0.1.286, por eso no se usa |
| Puerto propio de MUI desactivado | `MUI_Application.doc`: `MUIA_Application_UseRexx` (V10), `MUIA_Application_Base` |

