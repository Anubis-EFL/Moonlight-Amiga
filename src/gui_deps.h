/*
 * Moonlight-Amiga
 * Copyright (C) 2026 Anubis (Enrique Ferrari Lorenzo)
 *
 * Este programa es software libre: puedes redistribuirlo y/o modificarlo
 * segun los terminos de la Licencia Publica General de GNU, version 3
 * (GNU GPL v3), publicada por la Free Software Foundation.
 * Se distribuye SIN NINGUNA GARANTIA, ni siquiera la de COMERCIALIZACION o
 * IDONEIDAD PARA UN FIN CONCRETO. Ver el fichero COPYING.
 */
/*
 * gui_deps.h - "Buscar dependencias" (0.1.300): comprueba lo que Moonlight necesita en el Amiga y rellena el
 * informe que la ventana del plugin dibuja (struct MLGuiDeps, include/moonlight/gui_plugin.h, API 1.28).
 *
 * SIN COMPILAR con vbcc ni probar en el Amiga.
 */
#ifndef MOONLIGHT_GUI_DEPS_H
#define MOONLIGHT_GUI_DEPS_H

#include <moonlight/gui_plugin.h>

/* Rellena @out (lo pone a cero antes). Solo lee: abre y cierra bibliotecas, mira ficheros y pregunta a Picasso96 por su memoria. */
void GUID_Check(struct MLGuiDeps *out);

#endif
