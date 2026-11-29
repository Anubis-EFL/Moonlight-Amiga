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
 * art_file.h - la cache de caratulas en el Amiga: guardar el PNG tal cual, comprobarlo y crear los cajones
 *. Desde la 0.1.131 no se decodifica nada aqui: la ventana carga el PNG con MUI (Image.mui, "5:").
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#ifndef ML_ART_FILE_H
#define ML_ART_FILE_H

#define ML_ART_OK     0
#define ML_ART_E_ARGS (-100)
#define ML_ART_E_IO   (-101) /* no se pudo escribir un fichero o crear un cajon */

/* Memoria para el PNG recibido (AllocVec; NULL si no hay). */
void *ML_ArtAlloc(unsigned long size);
void ML_ArtFree(void *p);

/* Tamano del fichero @path en bytes, o -1 si no existe o no se lee. */
long ML_ArtFileSize(const char *path);

/* @path existe y empieza por la firma de un PNG. 1 si lo es. */
int ML_ArtPngOk(const char *path);

/* Escribe @len bytes en @path (lo crea de nuevo; si falla lo borra). 0 o ML_ART_E_IO. */
int ML_ArtSavePng(const char *path, const void *data, unsigned long len);

/* Crea el cajon @dir y los que falten antes (a partir del volumen "X:"). 0, o ML_ART_E_IO. */
int ML_ArtEnsureDir(const char *dir);

#endif
