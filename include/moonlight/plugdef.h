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
 * moonlight/plugdef.h - lo que necesita quien ESCRIBE un plugin (no el
 * programa): como se declara una funcion de la tabla y como se fabrica la
 * biblioteca. Los plugins lo incluyen; el programa, no.
 *
 * Un plugin se compone de tres partes (docs/API_PLUGINS.md, apartado 2):
 *
 *   plugins/common/plugstart.s   el Resident (la etiqueta que AmigaOS busca
 *                                 al cargar la biblioteca). Igual para todos.
 *   plugins/common/plugcore.c    iniciar, abrir, cerrar y descargar la
 *                                 biblioteca. Igual para todos.
 *   plugins/<nombre>/*.c         lo propio del plugin: sus funciones y estos
 *                                 cuatro simbolos:
 *
 *     const char ml_libname[]       nombre del fichero: "mui.mlplug"
 *     const char ml_libid[]         texto de la version
 *     const APTR ml_functable[]     tabla de funciones (ML_CORE_FUNCS, las
 *                                   cinco comunes, las once reservadas y
 *                                   las de la clase, y (APTR)-1 al final)
 *     const struct MLPlugDef ml_plugdef   funciones de inicio y final del plugin
 *
 * Las funciones de la tabla reciben sus argumentos en registros, como manda
 * el SFD de su clase. En vbcc eso se escribe con ML_REG().
 *
 * SIN PROBAR con vbcc (ver CHANGELOG.md, "Pendiente de probar").
 */
#ifndef MOONLIGHT_PLUGDEF_H
#define MOONLIGHT_PLUGDEF_H

#include <exec/types.h>
#include <moonlight/types.h>

/* Un argumento en un registro: ML_REG(a0) struct MLPlugInfo *info */
#ifdef __VBCC__
#define ML_REG(r) __reg(#r)
#else
#error "Los plugins se compilan con vbcc (ver docs/COMPILACION.md)"
#endif

/* Inicio y final de un plugin (la version la pone plugcore.c con ML_LIB_VERSION/ML_LIB_REVISION). */
struct MLPlugDef
{
	/*
	 * Se llama una vez, al cargarse la biblioteca en memoria, desde el
	 * sistema (no desde un proceso): no puede usar dos.library ni abrir
	 * nada que espere. Devuelve ML_OK o un MLERR_*. Para casi todos los
	 * plugins no hace nada: lo suyo va en Open.
	 */
	LONG (*Init)(void);
	/* Se llama una vez, justo antes de descargarse la biblioteca. */
	void (*Exit)(void);
};

/* Lo que define plugcore.c y el plugin completa (ver arriba). */
extern const char ml_libname[];
extern const char ml_libid[];
extern const APTR ml_functable[];
extern const struct MLPlugDef ml_plugdef;

/*
 * Las cuatro primeras entradas de toda tabla: abrir, cerrar, descargar y la
 * reservada del sistema. Estan hechas en plugcore.c.
 */
struct Library;
extern struct Library *ml_LibOpen(ML_REG(d0) ULONG version, ML_REG(a6) struct Library *base);
extern ULONG ml_LibClose(ML_REG(a6) struct Library *base);
extern ULONG ml_LibExpunge(ML_REG(a6) struct Library *base);
extern ULONG ml_LibNull(void);
#define ML_CORE_FUNCS (APTR)ml_LibOpen, (APTR)ml_LibClose, (APTR)ml_LibExpunge, (APTR)ml_LibNull

/*
 * Las posiciones 6 a 16 estan reservadas (docs/API_PLUGINS.md, apartado 5):
 * apuntan todas a una funcion que dice "no soportado". ml_Reserved esta en
 * plugcore.c.
 */
extern LONG ml_Reserved(void);
#define ML_R (APTR)ml_Reserved
#define ML_RESERVED_6_TO_16 ML_R, ML_R, ML_R, ML_R, ML_R, ML_R, ML_R, ML_R, ML_R, ML_R, ML_R

/* El final de la tabla de funciones. */
#define ML_FUNCS_END ((APTR)-1)

#endif /* MOONLIGHT_PLUGDEF_H */
