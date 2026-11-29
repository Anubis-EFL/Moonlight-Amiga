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
 * vc_sps.c - leer y reescribir el SPS de H.264. Ver vc_sps.h.
 *
 * Referencia: ITU-T H.264, 7.3.2.1.1 (SPS), E.1.1 (VUI) y E.1.2 (HRD). Solo se interpretan los campos que hacen
 * falta para llegar al VUI; ningun otro se cambia.
 */
#include "vc_sps.h"

#define RBSP_MAX 512 /* un SPS normal ocupa menos de 50 bytes */

/* ---- Lector de bits ----------------------------------------------------------------------------- */

struct rbits
{
	const unsigned char *d;
	unsigned long nbits;
	unsigned long pos;
	int err;
};

static unsigned long rd(struct rbits *b, int k)
{
	unsigned long v = 0;

	while (k-- > 0)
	{
		unsigned long bit = 0;

		if (b->pos >= b->nbits)
			b->err = 1;
		else
			bit = (b->d[b->pos >> 3] >> (7 - (b->pos & 7))) & 1;
		b->pos++;
		v = (v << 1) | bit;
	}
	return v;
}

static unsigned long rd_ue(struct rbits *b)
{
	int z = 0;
	unsigned long v;

	while (!b->err && rd(b, 1) == 0)
	{
		if (++z > 31)
		{
			b->err = 1;
			return 0;
		}
	}
	if (b->err)
		return 0;
	v = z ? rd(b, z) : 0;
	return ((1UL << z) - 1) + v;
}

static long rd_se(struct rbits *b)
{
	unsigned long k = rd_ue(b);

	return (k & 1) ? (long)((k + 1) >> 1) : -(long)(k >> 1);
}

/* ---- Escritor de bits --------------------------------------------------------------------------- */

struct wbits
{
	unsigned char *d;
	unsigned long cap; /* bytes */
	unsigned long pos; /* bits */
	int err;
};

static void put(struct wbits *w, unsigned long v, int k)
{
	while (k-- > 0)
	{
		unsigned long byte = w->pos >> 3;
		int sh = 7 - (int)(w->pos & 7);

		if (byte >= w->cap)
		{
			w->err = 1;
			return;
		}
		if (sh == 7)
			w->d[byte] = 0;
		if ((v >> k) & 1)
			w->d[byte] |= (unsigned char)(1 << sh);
		w->pos++;
	}
}

static void put_ue(struct wbits *w, unsigned long v)
{
	unsigned long x = v + 1;
	int n = 0;

	while ((x >> n) > 1)
		n++;
	put(w, 0, n);
	put(w, x, n + 1);
}

static void copy_bits(struct wbits *w, const unsigned char *src, unsigned long from, unsigned long to)
{
	struct rbits r;

	r.d = src;
	r.nbits = to;
	r.pos = from;
	r.err = 0;
	while (r.pos < to && !w->err)
		put(w, rd(&r, 1), 1);
}

/* ---- Interpretar el SPS ------------------------------------------------------------------------- */

struct spspos
{
	unsigned long VuiFlag;   /* posicion del bit vui_parameters_present_flag */
	unsigned long BrFlag;    /* posicion del bit bitstream_restriction_flag (solo con VUI) */
	unsigned long TrailBit;  /* posicion del bit "1" de cierre del RBSP */
};

static void skip_hrd(struct rbits *b)
{
	unsigned long cnt = rd_ue(b), i;

	if (cnt > 31)
	{
		b->err = 1;
		return;
	}
	rd(b, 4);
	rd(b, 4);
	for (i = 0; i <= cnt && !b->err; i++)
	{
		rd_ue(b);
		rd_ue(b);
		rd(b, 1);
	}
	rd(b, 20); /* cuatro campos de 5 bits */
}

static void skip_scaling_lists(struct rbits *b, int count)
{
	int i, j;

	for (i = 0; i < count && !b->err; i++)
	{
		if (rd(b, 1))
		{
			long last = 8, next = 8;
			int size = i < 6 ? 16 : 64;

			for (j = 0; j < size && !b->err; j++)
			{
				if (next != 0)
				{
					long delta = rd_se(b);

					next = (last + delta + 256) % 256;
				}
				last = next == 0 ? last : next;
			}
		}
	}
}

static int profile_has_chroma(long p)
{
	return p == 100 || p == 110 || p == 122 || p == 244 || p == 44 || p == 83 || p == 86 || p == 118 || p == 128 ||
	       p == 138 || p == 139 || p == 134 || p == 135;
}

static int parse_rbsp(const unsigned char *rbsp, unsigned long n, struct VCSpsInfo *in, struct spspos *ps)
{
	struct rbits b;
	long chroma = 1;
	unsigned long poc_type, i;
	int fmo;

	/* el bit "1" de cierre: el ultimo bit a 1 del ultimo byte distinto de cero */
	while (n > 0 && rbsp[n - 1] == 0)
		n--;
	if (n < 4)
		return 0;
	{
		int k = 0;

		while (!((rbsp[n - 1] >> k) & 1))
			k++;
		ps->TrailBit = (n - 1) * 8 + (7 - (unsigned long)k);
	}
	b.d = rbsp;
	b.nbits = ps->TrailBit; /* se lee hasta antes del bit de cierre */
	b.pos = 0;
	b.err = 0;

	in->Profile = (long)rd(&b, 8);
	rd(&b, 8);
	in->Level = (long)rd(&b, 8);
	rd_ue(&b); /* seq_parameter_set_id */
	if (profile_has_chroma(in->Profile))
	{
		chroma = (long)rd_ue(&b);
		if (chroma == 3)
			rd(&b, 1);
		rd_ue(&b);
		rd_ue(&b);
		rd(&b, 1);
		if (rd(&b, 1))
			skip_scaling_lists(&b, chroma != 3 ? 8 : 12);
	}
	rd_ue(&b); /* log2_max_frame_num_minus4 */
	poc_type = rd_ue(&b);
	if (poc_type == 0)
		rd_ue(&b);
	else if (poc_type == 1)
	{
		unsigned long cyc;

		rd(&b, 1);
		rd_se(&b);
		rd_se(&b);
		cyc = rd_ue(&b);
		if (cyc > 255)
			return 0;
		for (i = 0; i < cyc && !b.err; i++)
			rd_se(&b);
	}
	in->MaxNumRefFrames = (long)rd_ue(&b);
	rd(&b, 1); /* gaps_in_frame_num_value_allowed_flag */
	in->WidthMbs = (long)rd_ue(&b) + 1;
	in->HeightMapUnits = (long)rd_ue(&b) + 1;
	fmo = (int)rd(&b, 1); /* frame_mbs_only_flag */
	if (!fmo)
		rd(&b, 1);
	rd(&b, 1); /* direct_8x8_inference_flag */
	if (rd(&b, 1))
	{
		rd_ue(&b);
		rd_ue(&b);
		rd_ue(&b);
		rd_ue(&b);
	}
	ps->VuiFlag = b.pos;
	in->HasVui = (long)rd(&b, 1);
	in->HasRestriction = 0;
	in->NumReorder = -1;
	in->MaxDecBuffering = -1;
	in->VideoSignalPresent = 0;
	in->FullRange = 0;
	in->ColourPrimaries = in->Transfer = in->Matrix = 0;
	ps->BrFlag = 0;
	if (in->HasVui && !b.err)
	{
		int nal_hrd, vcl_hrd;

		if (rd(&b, 1)) /* aspect_ratio_info_present_flag */
		{
			if (rd(&b, 8) == 255)
				rd(&b, 32);
		}
		if (rd(&b, 1)) /* overscan_info_present_flag */
			rd(&b, 1);
		in->VideoSignalPresent = (long)rd(&b, 1);
		if (in->VideoSignalPresent)
		{
			rd(&b, 3);
			in->FullRange = (long)rd(&b, 1);
			if (rd(&b, 1)) /* colour_description_present_flag */
			{
				in->ColourPrimaries = (long)rd(&b, 8);
				in->Transfer = (long)rd(&b, 8);
				in->Matrix = (long)rd(&b, 8);
			}
		}
		if (rd(&b, 1)) /* chroma_loc_info_present_flag */
		{
			rd_ue(&b);
			rd_ue(&b);
		}
		if (rd(&b, 1)) /* timing_info_present_flag */
		{
			rd(&b, 32);
			rd(&b, 32);
			rd(&b, 1);
		}
		nal_hrd = (int)rd(&b, 1);
		if (nal_hrd)
			skip_hrd(&b);
		vcl_hrd = (int)rd(&b, 1);
		if (vcl_hrd)
			skip_hrd(&b);
		if (nal_hrd || vcl_hrd)
			rd(&b, 1); /* low_delay_hrd_flag */
		rd(&b, 1);     /* pic_struct_present_flag */
		ps->BrFlag = b.pos;
		in->HasRestriction = (long)rd(&b, 1);
		if (in->HasRestriction)
		{
			rd(&b, 1);
			rd_ue(&b);
			rd_ue(&b);
			rd_ue(&b);
			rd_ue(&b);
			in->NumReorder = (long)rd_ue(&b);
			in->MaxDecBuffering = (long)rd_ue(&b);
		}
	}
	/* un SPS bien leido acaba justo donde esta el bit de cierre */
	return !b.err && b.pos == ps->TrailBit;
}

/* ---- De Annex-B a RBSP y vuelta ----------------------------------------------------------------- */

/* Posicion de la cabecera de NAL (justo despues del codigo de inicio), o 0. */
static unsigned long nal_header_pos(const unsigned char *d, unsigned long len)
{
	unsigned long i;

	for (i = 0; i + 3 < len && i < 4; i++)
	{
		if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1)
			return (d[i + 3] & 0x1F) == 7 ? i + 3 : 0;
	}
	return 0;
}

static unsigned long unescape(const unsigned char *s, unsigned long len, unsigned char *out, unsigned long cap)
{
	unsigned long i, n = 0;
	int zeros = 0;

	for (i = 0; i < len; i++)
	{
		if (zeros >= 2 && s[i] == 3)
		{
			zeros = 0;
			continue;
		}
		if (n >= cap)
			return 0;
		out[n++] = s[i];
		zeros = s[i] == 0 ? zeros + 1 : 0;
	}
	return n;
}

int vc_sps_read(const unsigned char *data, unsigned long len, struct VCSpsInfo *info)
{
	unsigned char rbsp[RBSP_MAX];
	unsigned long h = nal_header_pos(data, len), n;
	struct spspos ps;

	if (!h || !info)
		return 0;
	n = unescape(data + h + 1, len - h - 1, rbsp, sizeof(rbsp));
	if (!n)
		return 0;
	return parse_rbsp(rbsp, n, info, &ps);
}

unsigned long vc_sps_patch(const unsigned char *data, unsigned long len, unsigned char *out, unsigned long outcap,
                           struct VCSpsInfo *orig)
{
	unsigned char rbsp[RBSP_MAX], wr[RBSP_MAX];
	unsigned long h = nal_header_pos(data, len), n, nbytes, i, o;
	struct spspos ps;
	struct VCSpsInfo in;
	struct wbits w;
	int zeros;

	if (!h)
		return 0;
	n = unescape(data + h + 1, len - h - 1, rbsp, sizeof(rbsp));
	if (!n || !parse_rbsp(rbsp, n, &in, &ps))
		return 0;
	if (orig)
		*orig = in;

	w.d = wr;
	w.cap = sizeof(wr);
	w.pos = 0;
	w.err = 0;
	copy_bits(&w, rbsp, 0, ps.VuiFlag);
	if (in.HasVui)
		copy_bits(&w, rbsp, ps.VuiFlag, ps.BrFlag); /* el VUI entero hasta bitstream_restriction_flag */
	else
	{
		put(&w, 1, 1); /* vui_parameters_present_flag */
		put(&w, 0, 8); /* aspecto, overscan, senal de video, chroma_loc, tiempos, HRD nal y vcl, pic_struct: ninguno */
	}
	put(&w, 1, 1);  /* bitstream_restriction_flag */
	put(&w, 1, 1);  /* motion_vectors_over_pic_boundaries_flag */
	put_ue(&w, 2);  /* max_bytes_per_pic_denom */
	put_ue(&w, 1);  /* max_bits_per_mb_denom */
	put_ue(&w, 16); /* log2_max_mv_length_horizontal */
	put_ue(&w, 16); /* log2_max_mv_length_vertical */
	put_ue(&w, 0);  /* max_num_reorder_frames */
	put_ue(&w, (unsigned long)(in.MaxNumRefFrames > 0 ? in.MaxNumRefFrames : 1)); /* max_dec_frame_buffering */
	put(&w, 1, 1);  /* rbsp_stop_one_bit */
	while (w.pos & 7)
		put(&w, 0, 1);
	if (w.err)
		return 0;
	nbytes = w.pos >> 3;

	/* de vuelta a Annex-B: el codigo de inicio y la cabecera de NAL tal como venian, y el RBSP con proteccion */
	if (h + 1 > outcap)
		return 0;
	for (o = 0; o <= h; o++)
		out[o] = data[o];
	zeros = 0;
	for (i = 0; i < nbytes; i++)
	{
		if (zeros >= 2 && wr[i] <= 3)
		{
			if (o >= outcap)
				return 0;
			out[o++] = 3;
			zeros = 0;
		}
		if (o >= outcap)
			return 0;
		out[o++] = wr[i];
		zeros = wr[i] == 0 ? zeros + 1 : 0;
	}
	return o;
}
