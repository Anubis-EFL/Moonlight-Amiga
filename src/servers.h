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
 * servers.h - leer y escribir la lista de servidores (ENV:Moonlight/Servers y ENVARC:Moonlight/Servers).
 *
 * El formato esta en servers_text.h. Igual que las preferencias: se lee ENV: y si no esta, ENVARC:; se escribe ENVARC: (lo
 * que sobrevive al apagado) y la copia de ENV:.
 */
#ifndef MOONLIGHT_SERVERS_H
#define MOONLIGHT_SERVERS_H

#include <moonlight/types.h>
#include <moonlight/gui_plugin.h>

#define SRV_FILE_ENV "ENV:Moonlight/Servers"
#define SRV_FILE_ENVARC "ENVARC:Moonlight/Servers"

/* Lee la lista en @m (ServerCount, ServerSel, Servers). Sin fichero no es un error: la lista queda vacia. ML_OK o MLERR_IO. */
LONG SRV_Load(struct MLGuiMain *m);

/* Escribe la lista (directamente, sin temporal: ver servers.c). ML_OK, o MLERR_IO si no se pudo escribir ENVARC: (un fallo en la copia de ENV: no cuenta). */
LONG SRV_Save(const struct MLGuiMain *m);

/* 0.1.206: si SRV_Save devuelve un error, el paso que fallo y el codigo de DOS (IoErr) en ese momento; para mostrarlos en la consola. */
extern const char *SRV_FailStep;
extern LONG SRV_FailIoErr;

#endif
