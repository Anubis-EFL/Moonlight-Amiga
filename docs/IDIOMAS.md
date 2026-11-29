# Idiomas (locale.library, 0.1.243)

SIN compilar con vbcc ni probar en el Amiga.

## Cómo funciona
- Los textos están en `catalogs/Moonlight.cd`: es el **español integrado**. `tools/mkstrings.py` lo convierte en `src/stream/mlstrings.h`
  (números `MSG_xxx` y la tabla de cadenas). `make -f Makefile.mk strings` lo vuelve a generar y además comprueba las traducciones (`.ct`):
  que los formatos (`%d`, `%lu`, `%s`) sean los mismos y estén en el mismo orden que en el español.
- `src/stream/mlloc.c` abre `locale.library` (V38) y el catálogo `Moonlight.catalog` con `OpenCatalogA` (`OC_BuiltInLanguage` = "español",
  `OC_BuiltInCodeSet` = 0). Busca en `PROGDIR:Catalogs/<idioma>/` y en `LOCALE:Catalogs/<idioma>/` (locale.doc). Con `pr_WindowPtr` = -1 durante la
  llamada para que DOS no pida volúmenes. Si falta la librería o el catálogo, `GetCatalogStr` devuelve la cadena en español.
- La tarea que usa los textos abre y cierra el catálogo (`ML_StreamRun`: `MLLoc_Open` al empezar, `MLLoc_Close` al acabar).

## Traducir
1. Copiar `catalogs/english.ct` con el nombre del idioma y traducir cada entrada (la línea siguiente al nombre). No cambiar nombres ni números.
2. Probar con `python3 tools/mkstrings.py catalogs/Moonlight.cd src/stream/mlstrings.h catalogs/<idioma>.ct` (no cambia nada si todo está bien).
3. Compilar el `.catalog` en el Amiga con FlexCat o CatComp y dejarlo en `Catalogs/<idioma>/Moonlight.catalog`. **Sin verificar** (herramientas que no
   están en el NDK): el orden y las opciones de línea de órdenes hay que comprobarlas con la versión instalada.

## Fases
- **1 (0.1.243):** cuadro de "conectando" (`session.c`, `vc_status.c`).
- **2a (0.1.244):** ventana principal del programa (`src/gui_main.c`): zona de preferencias rápidas (nombres y etiquetas de los selectores), línea de estado, pregunta de cerrar la
  aplicación y los avisos de consola que el usuario debe leer (no hay plugin de interfaz, API distinta, no se pudo abrir). Los mensajes de diagnóstico (memoria libre,
  cambio de interfaz en la consola...) se quedan en español, en el registro o con `VERBOSE`. Los ids de esta fase van del 100 al 175.
  Límites de las etiquetas: 32 bytes (`MLG_QUICK_LABEL`) y 12 los nombres de selector (`MLG_QUICK_NAME`); lo que no quepa se recorta.

- **2b (0.1.245):** acciones (`src/stream/actions.c`: emparejar, listar, carátulas, cerrar, comprobar servidores): 48 cadenas, ids 200 a 247. Son las líneas que `gui_main.c` copia a la línea de estado
  (`LastSay`). Se quedan en español los datos de diagnóstico (versión del servidor, tamaño y tipo del PNG, tiempos, pasos, error de AmiSSL). El aviso de «no hay red» de la ventana (id 144)
  ya no nombra Roadshow: «No se pudo abrir bsdsocket.library (¿hay una pila TCP/IP en marcha?)».

- **Revision de textos (0.1.246):** «Preferencias grabadas / en uso» sin el detalle de ENV:; el aviso de plugin no encontrado lleva el nombre del plugin pedido (o la lista mui/reaction si no se pidio ninguno);
  el aviso de /unpair dice la version del servidor; al acabar la sesion la linea de estado lleva el codigo y, si la ultima linea es un veredicto, solo su palabra: «Sesion terminada (codigo 0): PASA» (0.1.247).

- **2c (0.1.248):** los 4 motivos por los que se rechazan las preferencias (ancho multiplo de 32, alto par, tasa de bits, frecuencia de salida), ids 260 a 263. `prefs.c` sigue sin AmigaOS
  (lo usan las pruebas del PC) y da el motivo en español; `GUIP_ReasonText()` (`gui_prefs.c`) lo cambia por el del catalogo segun la preferencia culpable. `prefs_table.c` y el resto de
  `gui_prefs.c` no tienen texto para el usuario: los nombres publicados de las preferencias (`video.width`...) no se traducen. Las etiquetas de cada preferencia en el editor son de la fase 3.

- **3 (0.1.251):** plugins de interfaz `mui.mlplug` y `reaction.mlplug`: 55 textos compartidos, ids 300 a 360 (botones, menu Proyecto, titulos de los marcos, estados de los servidores,
  fichas, ventana Servidor, pestanas del editor de preferencias, «Automatico (el de mayor prioridad)», «Ninguno», «(no encontrado)», Usar/Guardar/Cancelar). Los guiones bajos marcan la letra de atajo
  (en el catalogo ingles se han elegido sin repetirse dentro de una ventana). **La ventana «Acerca de», su titulo y su boton NO estan en el catalogo** (el nombre del elemento del menu si, desde la 0.3.35), por decision del usuario, ni los nombres de las
  preferencias (`video.width`...) ni el titulo de la ventana del editor. Cada plugin enlaza su copia de `mlloc.c` (`plugloc.o`), abre el catalogo en `GUI_OpenTagList` y lo cierra en `GUI_Close`.
  En ReAction la tabla del menu es estatica y ya no puede llevar el texto: `ra_menu_init()` lo pone antes de crear la ventana.

- **4 (decidido, 0.1.251):** el overlay de estadisticas y los textos de diagnostico de los plugins de video se quedan como estan (el overlay, hasta pasarlo a Topaz).
- **5 (0.1.252):** mensajes de consola para el usuario: `main.c` (ids 700 a 711) y `session.c` (ids 400 a 439): errores y avisos (sin plugin de audio/video/entrada/mandos, sin identidad,
  sin certificado, calibracion de CPU...) y los informativos (salida pedida, desconectado desde la ventana, aplicacion cancelada en el servidor). Los avisos de plugin de interfaz de `main.c`
  usan los mismos textos que la ventana (ids 170 a 176). `main()` y `ML_StreamRun()` abren el catalogo todo el tiempo que dura el programa o la sesion.
  **Se quedan en español, como diagnostico:** los bloques de estadisticas del final (`audio:`, `entrada:`, `Cola:`, `Pacing:`, `Temporizador:`...), los tiempos del `/launch`, los textos de las
  etapas internas de LiStartConnection (los veredictos `PASA` / `FALLA` se tradujeron en la 0.1.253, ver abajo).

- **Veredicto (0.1.253):** `session.c` guarda el resultado en `Verdict` (`ML_StreamVerdict()`: `ML_VERDICT_NONE/PASS/FAIL`); ya no se reconoce por el texto. Las cuatro lineas de la consola
  (ids 442 a 445) y las dos palabras cortas de la linea de estado (440 PASS, 441 FAIL) salen del catalogo; `window_stream()` (main.c) pone la palabra en `summary` y la ventana la muestra:
  «Sesion terminada (codigo 0): PASA».

## Pendiente
- Hecho el repaso con el usuario de los 3 grupos; lo que reste es ajustar textos concretos en el `.cd`.
- El nombre del idioma integrado ("español") y la línea `## language` de los `.cd`/`.ct` están por comprobar con FlexCat.

- **0.3.35:** «Acerca de...» del menu (id 720) y el titulo de la ventana de video del modo ventana (id 721, `videocodecwin.mlplug` enlaza su copia de `mlloc.c`). El servidor por omision grabado como «Servidor» se muestra en el idioma actual.
