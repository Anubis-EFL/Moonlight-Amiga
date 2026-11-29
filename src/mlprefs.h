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
 * mlprefs.h - las preferencias dentro del programa (interfaz interna).
 *
 * Es la parte del programa que define, guarda en memoria, comprueba, lee y
 * escribe las preferencias. No es una biblioteca: son ficheros de src/ que se
 * compilan dentro de Moonlight (decision del proyecto, ver docs/PREFERENCIAS.md).
 *
 * Lo que ve un plugin de interfaz grafica es solo include/moonlight/prefs.h
 * (MLPrefSet); aqui esta lo que solo necesita el programa.
 *
 * Reparto en ficheros:
 *
 *   prefs_table.c   la tabla de descripciones: que preferencias hay
 *   prefs.c         valores en memoria, texto <-> valor, reglas, listado
 *   prefs_codec.c   el bloque MLPR: valores <-> bytes (sin tocar el disco)
 *   prefs_file.c    leer y escribir el fichero IFF (solo Amiga)
 *
 * Todo lo que no es prefs_file.c es codigo puro: no llama al sistema, y por
 * eso se prueba tambien en un PC (tests/host/).
 */
#ifndef MOONLIGHT_MLPREFS_H
#define MOONLIGHT_MLPREFS_H

#include <moonlight/prefs.h>

/*
 * Un juego de preferencias en memoria: la tabla (compartida) y sus valores.
 * Set es lo que se le entrega a un plugin de interfaz. Se crea con
 * MLP_Create() y se libera con MLP_Free(); nadie mas reserva ni libera nada
 * de lo que hay dentro.
 */
/* Plugins encontrados en disco, por clase (0.1.110, docs/PREFERENCIAS.md 4b): se indexan con MLMK_* (1 a 5). */
#define MLP_PLUG_KINDS 6   /* MLMK_Video..MLMK_Pad son 1..5; el 0 no se usa */
#define MLP_PLUG_MAX 8     /* cuantos nombres se guardan por clase */
#define MLP_PLUG_NAME 32   /* bytes por nombre, con el cero (como MaxLength 31 de module.*) */

struct MLPrefs
{
	struct MLPrefSet Set;
	char PlugNames[MLP_PLUG_KINDS][MLP_PLUG_MAX][MLP_PLUG_NAME];
	CONST_STRPTR PlugList[MLP_PLUG_KINDS][MLP_PLUG_MAX + 1]; /* terminadas en NULL: lo que ven las descripciones como Suggestions */
};

/* Lo que ha pasado al leer un bloque MLPR: nada de esto es un error. */
struct MLPDecodeStats
{
	ULONG Applied;  /* registros aplicados */
	ULONG Unknown;  /* identificadores que esta version no conoce (se ignoran) */
	ULONG Rejected; /* registros conocidos pero con tipo o valor que no vale (se ignoran) */
};

/* ---- La tabla ------------------------------------------------------------------ */

/* La tabla de descripciones. @count recibe cuantas hay. Nunca es NULL. */
const struct MLPrefDesc *MLP_GetTable(ULONG *count);

/* ---- Crear, copiar, liberar -------------------------------------------------------- */

/* Crea un juego con todos los valores por omision. NULL si falta memoria. */
struct MLPrefs *MLP_Create(void);

/* Libera un juego. Admite NULL. */
void MLP_Free(struct MLPrefs *prefs);

/*
 * Pone los nombres de los plugins encontrados de la clase @kind (MLMK_*) como propuestas de las preferencias de plugin de esa clase
 * (MLPF_PluginList), solo en este juego. Se guardan hasta MLP_PLUG_MAX nombres. 0.1.110.
 */
void MLP_SetPluginNames(struct MLPrefs *prefs, ULONG kind, CONST_STRPTR const *names, ULONG count);

/* Pone todos los valores por omision. */
void MLP_SetDefaults(struct MLPrefs *prefs);

/* Copia los valores de @src en @dst (los dos de MLP_Create). Es la copia de trabajo para un editor. */
void MLP_Copy(struct MLPrefs *dst, const struct MLPrefs *src);

/* ---- Buscar --------------------------------------------------------------------------- */

/* Posicion de la preferencia con ese identificador (MLPID_*), o -1. */
LONG MLP_FindId(const struct MLPrefs *prefs, ULONG id);

/* Posicion de la preferencia con ese nombre ("video.width"; mayusculas o minusculas), o -1. */
LONG MLP_FindName(const struct MLPrefs *prefs, CONST_STRPTR name);

/* ---- Leer y cambiar un valor ----------------------------------------------------------- */

/* El valor numerico, logico o de opcion. 0 si el identificador no existe. */
LONG MLP_GetNumber(const struct MLPrefs *prefs, ULONG id);

/* El texto de una preferencia de texto. "" si el identificador no existe. */
CONST_STRPTR MLP_GetString(const struct MLPrefs *prefs, ULONG id);

/* Cambia un valor numerico, logico o de opcion. MLERR_BADPARAM si no existe o no vale; no cambia nada. */
LONG MLP_SetNumber(struct MLPrefs *prefs, ULONG id, LONG value);

/* Cambia un texto. MLERR_BADPARAM si no existe o es mas largo que MaxLength; no cambia nada. */
LONG MLP_SetString(struct MLPrefs *prefs, ULONG id, CONST_STRPTR text);

/*
 * Cambia la preferencia @name con el valor escrito en @text, como llega de
 * la linea de ordenes o de un tipo de herramienta:
 *
 *   numero  decimal, o hexadecimal con $ o 0x; con signo si hace falta
 *   logico  yes/no, on/off, true/false, 1/0 (sin distinguir mayusculas)
 *   opcion  la etiqueta ("h264") o su numero
 *   texto   tal cual
 *
 * Devuelve ML_OK o MLERR_BADPARAM (nombre desconocido, texto que no se
 * entiende o valor fuera de limites). Si falla no cambia nada.
 */
LONG MLP_SetFromText(struct MLPrefs *prefs, CONST_STRPTR name, CONST_STRPTR text);

/* ---- Reglas que cruzan varias preferencias -------------------------------------------------- */

/*
 * Comprueba lo que los limites de cada preferencia por separado no pueden
 * decir: ancho multiplo de 32, alto par, tasa de bits y frecuencia de salida
 * con minimos. Devuelve ML_OK o MLERR_BADPARAM; en ese caso deja en @badId
 * la preferencia culpable y en @reason una frase para el usuario (cualquiera
 * de los dos punteros puede ser NULL).
 */
LONG MLP_Check(const struct MLPrefs *prefs, ULONG *badId, CONST_STRPTR *reason);

/* ---- El bloque MLPR (valores <-> bytes) -------------------------------------------------------- */

/*
 * Escribe todas las preferencias en @buf con el formato de docs/PREFERENCIAS.md,
 * apartado 2. Con @buf NULL solo calcula el tamano. @used recibe los bytes
 * que ocupa. MLERR_BADPARAM si @size no basta.
 */
LONG MLP_Encode(const struct MLPrefs *prefs, UBYTE *buf, ULONG size, ULONG *used);

/*
 * Lee un bloque MLPR y aplica lo que vale sobre @prefs; lo que no cabe en
 * esta version se ignora y se cuenta en @stats (puede ser NULL). Un bloque
 * cortado a medias devuelve MLERR_IO despues de haber aplicado lo anterior.
 */
LONG MLP_Decode(struct MLPrefs *prefs, const UBYTE *buf, ULONG length, struct MLPDecodeStats *stats);

/* ---- El fichero IFF (solo Amiga: prefs_file.c) ---------------------------------------------------- */

/* TRUE si el fichero existe. */
BOOL MLP_FileExists(CONST_STRPTR path);

/* Lee el fichero y aplica sus valores. MLERR_NODEVICE si falta iffparse.library; MLERR_IO si no se puede leer. */
LONG MLP_LoadFile(struct MLPrefs *prefs, CONST_STRPTR path, struct MLPDecodeStats *stats);

/* Escribe el fichero (lo abre vacio y escribe directamente, sin temporal). Crea el cajon si no existe. */
LONG MLP_SaveFile(const struct MLPrefs *prefs, CONST_STRPTR path);

/* Tras un MLP_SaveFile fallido: en que paso fue y el codigo de dos.library (IoErr) de ese momento (0.1.110). */
const char *MLP_SaveWhy(LONG *dos_error);

/* ---- Listado ------------------------------------------------------------------------------------------ */

/* Escribe en la salida estandar una linea "nombre = valor" por preferencia. */
void MLP_Print(const struct MLPrefs *prefs);

#endif /* MOONLIGHT_MLPREFS_H */
