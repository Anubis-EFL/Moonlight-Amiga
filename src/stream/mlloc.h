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
 * mlloc.h - los textos del programa en el idioma del usuario (locale.library, 0.1.243). SIN compilar con vbcc ni probar.
 *
 * Los textos estan en catalogs/Moonlight.cd (español, integrado en el programa: src/stream/mlstrings.h, que genera
 * tools/mkstrings.py). Si existe un catalogo en el idioma del usuario (PROGDIR:Catalogs/<idioma>/Moonlight.catalog o
 * LOCALE:Catalogs/<idioma>/Moonlight.catalog, locale.doc OpenCatalog) se usa; si no, o si no hay locale.library, sale el español integrado.
 *
 * Una tarea abre y cierra su propio catalogo: ML_StreamRun llama a MLLoc_Open al empezar y a MLLoc_Close al acabar, y todo lo que se
 * escribe en pantalla sale de esa tarea (nunca de los procesos del nucleo). La cadena que devuelve MLLoc_Str vale hasta MLLoc_Close:
 * quien la quiera guardar la copia.
 */
#ifndef MOONLIGHT_MLLOC_H
#define MOONLIGHT_MLLOC_H

#include "mlstrings.h"

void MLLoc_Open(void);                 /* abre locale.library y el catalogo si existen; se puede llamar varias veces (cuenta) */
void MLLoc_Close(void);                /* cierra lo que abrio la llamada de Open correspondiente */
const char *MLLoc_Str(long id);        /* el texto del id (MSG_xxx): catalogo o español integrado; nunca NULL */

#endif /* MOONLIGHT_MLLOC_H */
