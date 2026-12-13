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
 * servers_text.h - la lista de servidores como texto (el contenido del fichero ENVARC:Moonlight/Servers).
 *
 * Codigo puro (no llama al sistema): se prueba en un PC con tests/host/test_servers.c. Quien lee y escribe el fichero es
 * servers.c. Formato, texto Latin-1:
 *
 *   nombre<TAB>direccion<TAB>puerto      un servidor por linea (puerto vacio o 0 = 47989)
 *   #sel<TAB>nombre                      el servidor en uso (ultima linea)
 *
 * Las lineas vacias y las que empiezan por # y no son #sel se ignoran. Mas de MLG_MAX_SERVERS: se ignoran los sobrantes.
 */
#ifndef MOONLIGHT_SERVERS_TEXT_H
#define MOONLIGHT_SERVERS_TEXT_H

#include <moonlight/types.h>
#include <moonlight/gui_plugin.h>

#define SRV_DEFAULT_PORT 47989

/*
 * Lee @length bytes de @text y deja en @m ServerCount, ServerSel y Servers (lo demas de @m no se toca). Si no hay
 * #sel, o nombra un servidor que no esta, ServerSel es 0. Devuelve cuantos servidores leyo.
 */
ULONG SRV_Parse(const char *text, ULONG length, struct MLGuiMain *m);

/*
 * Escribe la lista en @buf (de @size bytes). Devuelve cuantos bytes escribio, o 0 si no cabe. No pone 0 final.
 * Los tabuladores y saltos de linea de los textos se guardan como espacios.
 */
ULONG SRV_Format(const struct MLGuiMain *m, char *buf, ULONG size);

/* Resultados de SRV_Merge */
#define SRV_MERGE_KNOWN 0 /* esa direccion y puerto ya estaban en la lista: no se toca */
#define SRV_MERGE_ADDED 1 /* se anadio al final (el resto de la lista no cambia de sitio) */
#define SRV_MERGE_FULL 2  /* la lista esta llena (MLG_MAX_SERVERS): no se anadio */
#define SRV_MERGE_RENAMED 3 /* 0.4.10: ya estaba con el nombre de omision ("Servidor") o sin nombre: ahora lleva el que dio la busqueda */

/*
 * Anade un servidor encontrado por la busqueda. Dos servidores son el mismo si tienen la misma
 * direccion (sin distinguir mayusculas) y el mismo puerto (0 = 47989). Si el nombre ya lo lleva otro servidor de otra
 * direccion, se anade con la direccion entre parentesis ("Salon (192.168.0.9)"). Un nombre vacio se sustituye por la
 * direccion. Los textos largos se recortan a lo que cabe. Pone a cero el estado del servidor nuevo.
 * 0.4.10: si el servidor ya estaba y su nombre es el de omision ("Servidor", "Server", "Serveur") o esta vacio, y la busqueda da un nombre, toma ese nombre
 * (SRV_MERGE_RENAMED; con la misma regla del choque de nombres, sin contarse a si mismo). Un nombre puesto por el usuario no se toca.
 */
ULONG SRV_Merge(struct MLGuiMain *m, const char *name, const char *address, ULONG port);

#endif
