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
 * plugin.h - el cargador de plugins del programa (src/plugin.c).
 *
 * Aplica el procedimiento de docs/API_PLUGINS.md, apartado 6:
 *
 *   1. mira el cajon PROGDIR:Plugins y toma los ficheros *.mlplug;
 *   2. abre cada uno con OpenLibrary() y le pide la ficha (GetInfo);
 *   3. descarta los que no valen (otra generacion de la API, tabla de
 *      funciones mas corta de lo que pide su clase, otra clase);
 *   4. elige: el que se llame como pide el usuario en las preferencias, o,
 *      si no pide ninguno, el de mayor prioridad;
 *   5. lo deja abierto para que el programa lo use, hasta PLG_Close().
 *
 * En la fase de busqueda no se toca ningun hardware: GetInfo solo rellena la
 * ficha. Abrir de verdad un plugin (su OpenTagList) lo hace quien lo usa.
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md).
 */
#ifndef MOONLIGHT_PLUGIN_H
#define MOONLIGHT_PLUGIN_H

#include <exec/libraries.h>
#include <moonlight/types.h>

/* Un plugin elegido y abierto. */
struct MLPlugin
{
	struct Library *Base;    /* la biblioteca abierta; NULL si no hay */
	struct MLPlugInfo Info;  /* su ficha */
	char File[128];          /* ruta con la que se abrio */
};

/*
 * Busca y abre un plugin de la clase @kind (MLMK_*). @wanted es el nombre
 * corto pedido ("mui") o NULL, "" o "auto" para el de mayor prioridad (en un empate, el de nombre menor; 0.1.110).
 *
 * Devuelve ML_OK (y rellena @out) o: MLERR_NODEVICE si no hay ninguno de esa
 * clase (o ninguno con ese nombre), MLERR_API si habia alguno pero de otra
 * generacion de la API.
 */
LONG PLG_Open(ULONG kind, CONST_STRPTR wanted, struct MLPlugin *out);

/*
 * Los nombres de los plugins de la clase @kind que hay en PROGDIR:Plugins y se pueden abrir (misma generacion de API, ficha valida),
 * en orden alfabetico, hasta @max, cada uno en un hueco de PLG_LIST_NAME bytes. Devuelve cuantos. Abre y cierra cada fichero: solo
 * para armar las listas de un editor de preferencias (docs/PREFERENCIAS.md 4b), no para el camino caliente.
 */
#define PLG_LIST_NAME 32
ULONG PLG_List(ULONG kind, char (*names)[PLG_LIST_NAME], ULONG max);

/*
 * Eleccion por orden (docs/SISTEMA_PLUGINS.md C3, 0.3.2): abre TODOS los plugins validos de la clase @kind (o solo el de nombre
 * @wanted) y los deja en @out[0..*count-1] ordenados por prioridad (mayor primero; en un empate, el de nombre menor), hasta
 * @max. Todos quedan abiertos: quien llama prueba su OpenTagList en ese orden, se queda con el primero que abre (MLERR_NODEVICE
 * = "no es para esta maquina o esta pila, pasa al siguiente") y cierra con PLG_Close los demas, tambien los que no probo.
 * Devuelve ML_OK con *count >= 1, o los mismos errores que PLG_Open (MLERR_NODEVICE, MLERR_API, MLERR_NOMEM) con *count = 0.
 * No cambia PLG_Open: las clases actuales siguen con un solo candidato.
 */
LONG PLG_OpenAll(ULONG kind, CONST_STRPTR wanted, struct MLPlugin *out, ULONG max, ULONG *count);

/* Cierra el plugin; se puede llamar con uno que no se llego a abrir. */
void PLG_Close(struct MLPlugin *plugin);

#endif /* MOONLIGHT_PLUGIN_H */
