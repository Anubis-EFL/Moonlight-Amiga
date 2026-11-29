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
 * mlio.h - transporte de bytes sobre una conexion (ML_NetIo).
 *
 * Una conexion se ve desde arriba como "enviar bytes" y "recibir bytes", sin saber si
 * debajo hay un socket de Roadshow (src/net/mlsockio.c), una sesion TLS que a su vez
 * va sobre un socket (src/net/mltls.c) o, en las pruebas del PC, otra cosa. Asi el
 * cliente HTTP (mlhttp_xchg.c) y el TLS se escriben una sola vez y se prueban en el PC.
 *
 * El plazo de la operacion entera (conectar, apretones, peticion, respuesta) lo guarda
 * quien crea el ML_NetIo, no se pasa en cada llamada: recv devuelve ML_IO_TIMEOUT
 * cuando ese plazo se agota. (T10).
 */
#ifndef ML_IO_H
#define ML_IO_H

#define ML_IO_ERROR   (-1)   /* fallo de la conexion */
#define ML_IO_TIMEOUT (-2)   /* se acabo el plazo sin que llegaran datos */

typedef struct ML_NetIo {
	void *ctx;
	/* Manda los 'len' bytes. Devuelve len, o ML_IO_ERROR / ML_IO_TIMEOUT. */
	int (*send)(void *ctx, const void *data, int len);
	/* Espera datos y los lee (hasta 'max' bytes). Devuelve los bytes leidos (> 0), 0 si el
	 * otro extremo cerro la conexion con orden, ML_IO_TIMEOUT o ML_IO_ERROR. */
	int (*recv)(void *ctx, void *buf, int max);
} ML_NetIo;

#endif
