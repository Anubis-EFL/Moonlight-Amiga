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
 * applist.h - lista de aplicaciones del servidor (Sunshine/GFE), paso I3b.
 * Parte pura: XML -> estructuras.
 */
#ifndef ML_APPLIST_H
#define ML_APPLIST_H

typedef struct ML_App {
	char idText[16];     /* ID tal como lo da el servidor (recortado a 15 caracteres) */
	long id;             /* idText como entero con signo de 32 bits; 0 si idOk es 0 */
	int  idOk;           /* 1 si idText es un entero que cabe en 32 bits con signo */
	char title[96];      /* AppTitle decodificado, UTF-8; vacio si el servidor lo da vacio */
	int  hdr;            /* IsHdrSupported (0 si falta) */
} ML_App;

/*
 * XML -> apps[0..max). Devuelve cuantas escribio (0..max), -1 si no es la respuesta esperada
 * (sin <root o sin status_code) o -2 si status_code != 200. *total (si no es NULL) es el numero
 * real de <App> del XML: si es mayor que max hubo recorte.
 */
int ML_AppListParse(const char *xml, ML_App *apps, int max, int *total);

/* "/applist?uniqueid=...&uuid=<32 hex>"; 'out' >= 96 bytes. */
void ML_AppListPath(unsigned long seed, char *out);

#endif
