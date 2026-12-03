# Cambios

## 0.4 (03.12.2026)

Soporte de H.265, registro apagado por omisión y un aviso de mala conexión más coherente. Resume lo hecho desde la 0.3.38 (primera versión pública).

### Novedades

- **H.265 completo.** El programa pide H.265 de verdad (antes `h265` se aceptaba pero se pedía H.264). Necesita `rpivid.codec` (emu68-driver-stack) y un servidor que ofrezca HEVC. Probado en el Amiga en pantalla completa y en ventana, con la misma latencia percibida que H.264.
- **`video.codec=auto` elige de verdad.** Pide H.265 si el servidor ofrece HEVC y el decodificador lo admite a ese tamaño; si no, usa H.264 sin molestar. `h264` pide siempre H.264. Si pides `h265` y no se puede, usa H.264 y lo avisa: en la consola, en el registro y unos segundos sobre el vídeo.
- **Cuidado al actualizar:** quien tenga `rpivid.codec` y un Sunshine con HEVC pasará a H.265 sin tocar nada. Para volver a H.264, `video.codec=h264`.
- **Estadísticas con el códec activo.** El cuadro sobre el vídeo (Ctrl+Alt+Shift+S) muestra `H.264` o `H.265`, y el resumen final indica el códec con que se abrió el decodificador.
- **Registro apagado por omisión.** `MLStream.log` ya no se escribe salvo que se pida. Preferencia nueva `misc.log` con tres niveles: `off` (por omisión), `events` (eventos y errores) y `all` (todo, con una línea de estado por segundo). Para investigar un fallo, activa `misc.log=all` antes de repetirlo.
- **Aviso de mala conexión sin ventana.** En modo ventana ya no se abre la ventana de aviso de MUI/ReAction (robaba el foco): sale solo la línea roja sobre el vídeo, igual que en pantalla completa, y desaparece cuando vuelve la conexión.
- **«Buscar dependencias...» comprueba `rpivid.codec`.** Sale en el grupo de vídeo; si falta, la nota dice que sin él no hay H.265 (es opcional).
- **Catálogos.** Cuatro textos nuevos (306 en total) en español, inglés, alemán, francés e italiano.

### Cambios menores

- El requisito de hardware dice ahora «PI4/CM4» (Pi 4 o CM4) en toda la documentación.
- Sección «Licencia» del README ampliada (GPLv3 y componentes de terceros).
- Documentación al día: README, guías (con un capítulo «Novedades de la 0.4») y leeme de los cinco idiomas, y documentos técnicos.
- API de plugins sin cambios (0.31): los plugins de la 0.3.38 siguen siendo compatibles en lo que no toca H.265, pero hay que instalar los nuevos para usar H.265.

## 0.3.38 (29.11.2026)

Primera versión publicada.
