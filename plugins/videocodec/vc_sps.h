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
 * vc_sps.h - leer y reescribir el SPS (H.264) que llega del servidor (0.1.85).
 *
 * Sin dependencias del sistema (solo tipos de C): se prueba en el PC con tests/host/stream/test_sps.c.
 *
 * vc_sps_read:  solo lectura; saca de un SPS lo que importa a la cola del decodificador.
 * vc_sps_patch: copia el SPS poniendo en su VUI "bitstream_restriction" con max_num_reorder_frames = 0 y
 *               max_dec_frame_buffering = max_num_ref_frames (minimo 1). Todo lo demas del SPS (VUI incluido:
 *               rango y matriz de color, tiempos, HRD) queda igual bit a bit. Es lo que hacen otros clientes de
 *               Moonlight para que un decodificador por hardware no retenga fotogramas.
 *
 * Los datos van en Annex-B: codigo de inicio (00 00 01 o 00 00 00 01), cabecera de NAL (tipo 7) y el RBSP con
 * sus bytes de proteccion (00 00 03). Si el SPS no se entiende, las dos funciones devuelven 0 y el que llama
 * debe usar el original sin tocar.
 */
#ifndef VC_SPS_H
#define VC_SPS_H

struct VCSpsInfo
{
	long Profile, Level;
	long MaxNumRefFrames;
	long WidthMbs, HeightMapUnits; /* *_minus1 + 1 */
	long HasVui;
	long HasRestriction;           /* el VUI traia bitstream_restriction */
	long NumReorder;               /* -1 si no habia */
	long MaxDecBuffering;          /* -1 si no habia */
	long VideoSignalPresent;
	long FullRange;
	long ColourPrimaries, Transfer, Matrix; /* 0 si no habia descripcion de color */
};

/* 1 si el SPS se leyo entero (@info relleno); 0 si no. */
int vc_sps_read(const unsigned char *data, unsigned long len, struct VCSpsInfo *info);

/*
 * Reescribe el SPS en @out (de @outcap bytes). Devuelve el largo nuevo, o 0 si no se pudo (entonces @out no vale).
 * @orig, si no es NULL, recibe lo que traia el original.
 */
unsigned long vc_sps_patch(const unsigned char *data, unsigned long len, unsigned char *out, unsigned long outcap,
                           struct VCSpsInfo *orig);

#endif /* VC_SPS_H */
