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
 * ll_map.h - la traduccion de lowlevel.mlplug, SIN nada de AmigaOS: solo numeros. Se prueba en el PC
 * (tests/host/input/test_llmap.c). Lo que lee de lowlevel.library lo hace ll_plugin.c; aqui solo esta
 * que se hace con lo leido (docs/MANDOS.md apartado 4.2).
 *
 *   - ll_buttons(): botones del pad CD32 / joystick -> MLIP_*.
 *   - ll_axis(): eje analogico de 8 bits sin signo -> 16 bits con signo, con centro y zona muerta.
 *   - ll_port_*: cuando un puerto "tiene" un mando y cuando deja de tenerlo (un joystick se detecta con
 *     varias lecturas, asi que no se da de baja por una sola lectura mala).
 *
 * Los valores LLM_* son los de NDK3.2 libraries/lowlevel.h y de lowlevel_ext.h de Neptune; ll_plugin.c
 * comprueba en compilacion que coinciden.
 *
 * SIN PROBAR en el Amiga (la parte de aqui si, en el PC).
 */
#ifndef LL_MAP_H
#define LL_MAP_H

/* ---- lo que devuelve ReadJoyPort (copia de lowlevel.h y lowlevel_ext.h) ------------------------- */

#define LLM_TYPE_MASK 0xF0000000UL
#define LLM_TYPE_NOTAVAIL 0x00000000UL
#define LLM_TYPE_GAMECTLR 0x10000000UL
#define LLM_TYPE_MOUSE 0x20000000UL
#define LLM_TYPE_JOYSTK 0x30000000UL
#define LLM_TYPE_UNKNOWN 0x40000000UL
#define LLM_TYPE_ANALOGUE 0xE0000000UL /* lowlevel_ext.h de Neptune */

#define LLM_BTN_BLUE (1UL << 23)
#define LLM_BTN_RED (1UL << 22)
#define LLM_BTN_YELLOW (1UL << 21)
#define LLM_BTN_GREEN (1UL << 20)
#define LLM_BTN_FORWARD (1UL << 19)
#define LLM_BTN_REVERSE (1UL << 18)
#define LLM_BTN_PLAY (1UL << 17)

#define LLM_JOY_UP (1UL << 3)
#define LLM_JOY_DOWN (1UL << 2)
#define LLM_JOY_LEFT (1UL << 1)
#define LLM_JOY_RIGHT (1UL << 0)

#define LLM_ANALOGUE_PORT_MAGIC (1UL << 16) /* se suma al numero de puerto para pedir la lectura analogica */
#define LLM_XAXIS(v) ((unsigned long)((v) & 0xFFUL))
#define LLM_YAXIS(v) ((unsigned long)(((v) >> 8) & 0xFFUL))

/* ---- lo que se entrega (los MLIP_* de input_plugin.h; ll_plugin.c comprueba que coinciden) ------- */

#define LLM_A (1UL << 0)
#define LLM_B (1UL << 1)
#define LLM_X (1UL << 2)
#define LLM_Y (1UL << 3)
#define LLM_UP (1UL << 4)
#define LLM_DOWN (1UL << 5)
#define LLM_LEFT (1UL << 6)
#define LLM_RIGHT (1UL << 7)
#define LLM_START (1UL << 8)
#define LLM_LSHOULDER (1UL << 10)
#define LLM_RSHOULDER (1UL << 11)

#define LL_PORTS 4         /* puertos 0 a 3 de lowlevel.library */
#define LL_GONE_READS 64   /* lecturas seguidas sin mando antes de darlo de baja (~0,5 s a 8 ms) */
#define LL_DEAD 10         /* zona muerta del eje analogico, en unidades de 8 bits */

/* Es un puerto con mando? El raton, lo desconocido y lo no disponible no cuentan (docs/MANDOS.md 4.2). */
static unsigned long ll_is_pad_type(unsigned long raw)
{
	unsigned long t = raw & LLM_TYPE_MASK;

	return t == LLM_TYPE_GAMECTLR || t == LLM_TYPE_JOYSTK;
}

/* Botones y direccion de una lectura -> MLIP_*. Mapa de docs/MANDOS.md 4.2 (el joystick solo da rojo y azul). */
static unsigned long ll_buttons(unsigned long raw)
{
	unsigned long b = 0;

	if (raw & LLM_BTN_RED)     b |= LLM_A;
	if (raw & LLM_BTN_BLUE)    b |= LLM_B;
	if (raw & LLM_BTN_YELLOW)  b |= LLM_X;
	if (raw & LLM_BTN_GREEN)   b |= LLM_Y;
	if (raw & LLM_BTN_FORWARD) b |= LLM_RSHOULDER;
	if (raw & LLM_BTN_REVERSE) b |= LLM_LSHOULDER;
	if (raw & LLM_BTN_PLAY)    b |= LLM_START;
	if (raw & LLM_JOY_UP)      b |= LLM_UP;
	if (raw & LLM_JOY_DOWN)    b |= LLM_DOWN;
	if (raw & LLM_JOY_LEFT)    b |= LLM_LEFT;
	if (raw & LLM_JOY_RIGHT)   b |= LLM_RIGHT;
	return b;
}

/*
 * Un eje de 8 bits sin signo -> -32768..32767, respecto de @center (el valor en reposo; lowlevel.doc.patch dice
 * que no tiene por que ser 128). Dentro de +-LL_DEAD del centro da 0. Los extremos del recorrido (0 y 255) dan
 * -32768 y 32767 aunque el centro no este en medio. Devuelve +arriba/+derecha segun el eje tal cual viene;
 * la inversion del eje Y la hace quien llama.
 */
static int ll_axis(unsigned long v, unsigned long center)
{
	long d, span, r;

	if (v > 255UL) v = 255UL;
	if (center < 1UL) center = 1UL;       /* evita dividir por cero en los extremos */
	if (center > 254UL) center = 254UL;
	d = (long)v - (long)center;
	if (d >= -LL_DEAD && d <= LL_DEAD)
		return 0;
	if (d > 0)
	{
		span = 255L - (long)center;       /* >= 1 */
		r = (d * 32767L) / span;
		if (r > 32767L) r = 32767L;
	}
	else
	{
		span = (long)center;              /* >= 1 */
		r = (d * 32768L) / span;
		if (r < -32768L) r = -32768L;
	}
	return (int)r;
}

/* ---- presencia de un mando en un puerto ------------------------------------------------------ */

struct LLPort
{
	unsigned char Present;    /* hay un mando ahora */
	unsigned char Announced;  /* ya se dio MLIT_PadArrival(Present=1) */
	unsigned short Missing;   /* lecturas seguidas sin mando mientras Present */
	unsigned char HaveCenter; /* ya se tomo el centro del eje analogico */
	unsigned char CenterX, CenterY;
};

#define LL_PORT_NONE 0
#define LL_PORT_ARRIVED 1  /* acaba de aparecer (hay que avisar) */
#define LL_PORT_GONE 2     /* ha desaparecido (hay que avisar) */

/* Pone un puerto como vacio. */
static void ll_port_init(struct LLPort *p)
{
	p->Present = 0;
	p->Announced = 0;
	p->Missing = 0;
	p->HaveCenter = 0;
	p->CenterX = p->CenterY = 128;
}

/*
 * Una lectura del puerto (@raw = ReadJoyPort digital). Devuelve LL_PORT_*:
 * ARRIVED la primera vez que hay mando, GONE cuando faltan LL_GONE_READS lecturas seguidas, NONE si no cambia nada
 * que avisar. Un mando que ya estaba presente al abrir (Present=1, Announced=0) da ARRIVED en la primera lectura
 * buena, que es lo que lleva MLIT_PadArrival al programa.
 */
static int ll_port_read(struct LLPort *p, unsigned long raw)
{
	if (ll_is_pad_type(raw))
	{
		p->Missing = 0;
		p->Present = 1;
		if (!p->Announced)
		{
			p->Announced = 1;
			return LL_PORT_ARRIVED;
		}
		return LL_PORT_NONE;
	}
	if (p->Present)
	{
		if (++p->Missing >= LL_GONE_READS)
		{
			int was = p->Announced;

			ll_port_init(p);
			return was ? LL_PORT_GONE : LL_PORT_NONE;
		}
	}
	return LL_PORT_NONE;
}

/* TRUE si la version de lowlevel.library trae la lectura analogica de Neptune (40.27 o mas). */
static int ll_has_analogue(unsigned long version, unsigned long revision)
{
	return version > 40UL || (version == 40UL && revision >= 27UL);
}

#endif /* LL_MAP_H */
