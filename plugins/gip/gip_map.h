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
 * gip_map.h - la logica de gip.mlplug SIN nada de AmigaOS: solo bytes y numeros. Se prueba en el PC
 * (tests/host/input/test_gipmap.c). Lo que habla con Neptune lo hace gip_plugin.c; aqui esta que significan los
 * bytes (docs/MANDOS_GIP.md apartado 3).
 *
 * Fuente: MS-GIPUSB (Microsoft, 26.09.2024; PDF publico de Microsoft), secciones 2.2.10 (cabecera), 3.1.5.5.1 (Hello),
 * 3.1.5.5.5 (Set Device State), 3.1.5.6.1.1 (informe de entrada), 2.2.9 (interfaz USB). El PDF NO trae las tablas del
 * ACK (Protocol Control) ni del Guide (0x07): esas dos partes estan marcadas SIN COMPROBAR.
 *
 *   - gip_next_msg():   saca un mensaje de una transferencia (cabecera de 4 bytes; varios por transferencia).
 *   - gip_hello():      Hello -> VID/PID.
 *   - gip_input():      informe 0x20 -> botones MLIP_*, gatillos 0-255, palancas.
 *   - gip_guide():      0x07 -> Guide pulsado / suelto (SIN COMPROBAR el formato).
 *   - gip_build_start() / gip_next_seq(): paquete de salida "Set Device State: Start".
 *   - struct GipSlot / gip_slot_msg(): el estado de un mando y que hay que hacer tras cada mensaje.
 *
 * SIN PROBAR en el Amiga (la parte de aqui si, en el PC, contra vectores construidos a mano desde las tablas).
 */
#ifndef GIP_MAP_H
#define GIP_MAP_H

/* ---- comandos (tipo de mensaje, byte 0) ---------------------------------------------------------- */
#define GIPM_CMD_ACK 0x01   /* Protocol Control */
#define GIPM_CMD_HELLO 0x02
#define GIPM_CMD_METADATA 0x04 /* Metadata: peticion (host) y respuesta (mando; larga, fragmentada) */
#define GIPM_CMD_STATE 0x05 /* Set Device State */
#define GIPM_CMD_GUIDE 0x07 /* Guide Button Status */
#define GIPM_CMD_RUMBLE 0x09
#define GIPM_CMD_INPUT 0x20 /* Gamepad Input Report */

/* ---- banderas (byte 1) ------------------------------------------------------------------------------ */
#define GIPM_F_FRAGMENT 0x80
#define GIPM_F_SYSTEM 0x20
#define GIPM_F_ACME 0x10    /* el emisor pide ACK */
#define GIPM_F_EXPANSION 0x07

#define GIPM_HDR 4          /* cabecera sin fragmentar y con longitud de un byte */
#define GIPM_MAX_PACKET 64  /* MTU de interrupcion (2.2.9.1) */
#define GIPM_STATE_START 0x00

/* ---- botones del informe de entrada (los MLIP_* de input_plugin.h; gip_plugin.c comprueba que coinciden) */
#define GIPM_A (1UL << 0)
#define GIPM_B (1UL << 1)
#define GIPM_X (1UL << 2)
#define GIPM_Y (1UL << 3)
#define GIPM_UP (1UL << 4)
#define GIPM_DOWN (1UL << 5)
#define GIPM_LEFT (1UL << 6)
#define GIPM_RIGHT (1UL << 7)
#define GIPM_START (1UL << 8)
#define GIPM_BACK (1UL << 9)
#define GIPM_LSHOULDER (1UL << 10)
#define GIPM_RSHOULDER (1UL << 11)
#define GIPM_LSTICK (1UL << 12)
#define GIPM_RSTICK (1UL << 13)
#define GIPM_GUIDE (1UL << 14)

#define GIPM_INPUT_LEN 14   /* longitud de la carga del informe estandar */

/* El PDF da el rango (-32768..32767) pero no dice si arriba es positivo. XInput y MLInputPad si (arriba = positivo):
 * se toma asi. SIN COMPROBAR: si con el mando real sale al reves, se cambia a 1 aqui. */
#define GIPM_Y_INVERT 0

struct GipMsg
{
	unsigned char Cmd, Flags, Seq;
	unsigned long Len;                 /* longitud de la carga */
	const unsigned char *Payload;
	unsigned long Used;                /* bytes que ocupa el mensaje entero (cabecera + carga) */
};

struct GipPad
{
	unsigned long Buttons;             /* GIPM_* */
	unsigned char LT, RT;              /* 0 a 255 */
	short LX, LY, RX, RY;
};

/*
 * Saca el mensaje que empieza en buf[0]. 1 si es valido; 0 si no queda ninguno o no se entiende: un mensaje cortado,
 * con la longitud en varios bytes (bit 7) o fragmentado (Fragment) se descarta con lo que le siga, porque no se sabe
 * donde acaba (los fragmentos no se implementan).
 */
static int gip_next_msg(const unsigned char *buf, unsigned long len, struct GipMsg *m)
{
	unsigned long plen;

	if (!buf || !m || len < GIPM_HDR)
		return 0;
	if (buf[1] & GIPM_F_FRAGMENT)
		return 0;
	if (buf[3] & 0x80)
		return 0;
	plen = buf[3];
	if (len < GIPM_HDR + plen)
		return 0;
	m->Cmd = buf[0];
	m->Flags = buf[1];
	m->Seq = buf[2];
	m->Len = plen;
	m->Payload = buf + GIPM_HDR;
	m->Used = GIPM_HDR + plen;
	return 1;
}

/* ---- cabecera completa: longitud variable y fragmentos (0.3.7) --------------------------------------------------
 * ADITIVO: gip_next_msg() de arriba no cambia (sigue descartando lo que no entiende) y es lo que usa el plugin hoy.
 * Esto es para quien lea mensajes largos, p. ej. la respuesta de Metadata (comando 0x04, que el plugin no pide aun).
 *
 * Reglas (MS-GIPUSB 2.2.10, 2.2.10.4 y 3.1.5.2; contrastadas con los datos de xone, Linux, sin copiar su codigo):
 *   - Cabecera: Tipo, Flags, Secuencia y la longitud de la carga. La longitud (y el campo TLO) es un entero de
 *     7 bits por byte, el bajo primero; el bit 7 de cada byte dice que sigue otro (maximo 4 bytes).
 *   - Si Flags tiene Fragment (bit 7), tras la longitud va el campo TLO: con InitFrag (bit 6) es la longitud TOTAL del
 *     mensaje (primer fragmento); sin InitFrag es el DESPLAZAMIENTO de este fragmento dentro del mensaje.
 *   - Hacia el host la cabecera puede tener longitud impar (el PDF solo exige par hacia el dispositivo): no se da por
 *     supuesto ningun relleno al leer.
 *   - Un fragmento de carga 0 con desplazamiento = longitud total es el cierre ("Metadata Complete", 0xA0).
 */
#define GIPM_F_INITFRAG 0x40
#define GIPM_VARINT_MAX 4

struct GipMsgX
{
	unsigned char Cmd, Flags, Seq;
	unsigned long Len;                 /* longitud de la carga de ESTE paquete */
	unsigned long Tlo;                 /* con Fragment: longitud total (InitFrag) o desplazamiento; si no, 0 */
	const unsigned char *Payload;
	unsigned long HdrLen;              /* bytes de cabecera, TLO incluido */
	unsigned long Used;                /* HdrLen + Len */
};

/* Entero de 7 bits por byte (bajo primero). Devuelve los bytes que ocupa (1 a 4), o 0 si se corta o pasa de 4. */
static unsigned long gip_varint(const unsigned char *p, unsigned long n, unsigned long *val)
{
	unsigned long i, v = 0;

	for (i = 0; i < n && i < GIPM_VARINT_MAX; i++)
	{
		v |= (unsigned long)(p[i] & 0x7F) << (7 * i);
		if (!(p[i] & 0x80))
		{
			*val = v;
			return i + 1;
		}
	}
	return 0;
}

/* Como gip_next_msg() pero entiende longitud variable y fragmentos. 1 si el mensaje (cabecera y carga) esta entero. */
static int gip_next_msg_x(const unsigned char *buf, unsigned long len, struct GipMsgX *m)
{
	unsigned long h = 3, n, plen = 0, tlo = 0;

	if (!buf || !m || len < GIPM_HDR)
		return 0;
	n = gip_varint(buf + h, len - h, &plen);
	if (!n)
		return 0;
	h += n;
	if (buf[1] & GIPM_F_FRAGMENT)
	{
		n = gip_varint(buf + h, len - h, &tlo);
		if (!n)
			return 0;
		h += n;
	}
	if (plen > len - h)
		return 0;
	m->Cmd = buf[0];
	m->Flags = buf[1];
	m->Seq = buf[2];
	m->Len = plen;
	m->Tlo = tlo;
	m->Payload = buf + h;
	m->HdrLen = h;
	m->Used = h + plen;
	return 1;
}

/*
 * Reensamblado de un mensaje fragmentado (3.1.5.2). Un mensaje cada vez por mando: los fragmentos de uno comparten
 * Cmd y Secuencia. Fragmentos fuera de orden se descartan (el PDF: "los fragmentos mas alla del desplazamiento
 * esperado se descartan y se reenvian en orden"); la respuesta a eso es un ACK con lo recibido (gip_build_ack).
 */
#define GIPM_ASM_MAX 1024 /* tope de un mensaje reensamblado; los de Metadata de un mando caben de sobra */

#define GIPA_IGNORED 0 /* no era un fragmento, no encaja o llega fuera de orden: no se ha tocado nada */
#define GIPA_PART 1    /* fragmento guardado, faltan datos */
#define GIPA_DONE 2    /* mensaje completo: Buf[0..Total) */
#define GIPA_END 3     /* cierre (fragmento vacio en Total) tras GIPA_DONE */
#define GIPA_ERROR (-1) /* total mayor que GIPM_ASM_MAX o fragmento que se sale del total: se abandona */

struct GipAsm
{
	int Active;                        /* hay un mensaje a medias */
	int Done;                          /* ya se entrego completo (espera el cierre) */
	unsigned char Cmd, Seq;
	unsigned long Total, Got;
	unsigned char Buf[GIPM_ASM_MAX];
};

static void gip_asm_reset(struct GipAsm *a)
{
	a->Active = a->Done = 0;
	a->Cmd = a->Seq = 0;
	a->Total = a->Got = 0;
}

static int gip_asm_feed(struct GipAsm *a, const struct GipMsgX *m)
{
	unsigned long i, off;

	if (!a || !m || !(m->Flags & GIPM_F_FRAGMENT))
		return GIPA_IGNORED;
	if (m->Flags & GIPM_F_INITFRAG)
	{
		gip_asm_reset(a); /* un primer fragmento nuevo abandona lo que hubiera */
		if (m->Tlo > GIPM_ASM_MAX || m->Len > m->Tlo)
			return GIPA_ERROR;
		a->Active = 1;
		a->Cmd = m->Cmd;
		a->Seq = m->Seq;
		a->Total = m->Tlo;
		off = 0;
	}
	else
	{
		if (!a->Active || m->Cmd != a->Cmd || m->Seq != a->Seq)
			return GIPA_IGNORED;
		off = m->Tlo;
		if (m->Len == 0 && a->Done && off == a->Total)
		{
			gip_asm_reset(a);
			return GIPA_END;
		}
		if (a->Done)
			return GIPA_IGNORED;
		if (off != a->Got)
			return GIPA_IGNORED; /* fuera de orden: se descarta y se reenviara */
		if (off + m->Len > a->Total)
		{
			gip_asm_reset(a);
			return GIPA_ERROR;
		}
	}
	for (i = 0; i < m->Len; i++)
		a->Buf[off + i] = m->Payload[i];
	a->Got = off + m->Len;
	if (a->Got == a->Total)
	{
		a->Done = 1;
		return GIPA_DONE;
	}
	return GIPA_PART;
}

/* El mensaje (o fragmento) pide ACK: Flags bit 4 (ACME). */
static int gip_ack_wanted(const struct GipMsgX *m)
{
	return m && (m->Flags & GIPM_F_ACME) ? 1 : 0;
}

/*
 * ACK = mensaje 0x01 (Protocol Control), Flags System (+ indice de expansion del mensaje confirmado), la MISMA secuencia
 * que el confirmado, carga de 9 bytes. SIN COMPROBAR EN EL MANDO: el PDF solo da el tamano (0x09) y que el primer byte es
 * el codigo de control; el resto sale de lo que hace xone (Linux): [0] 0, [1] comando confirmado, [2] Flags de la
 * respuesta (System + expansion), [3..4] bytes recibidos seguidos (little endian), [5..6] 0, [7..8] bytes que faltan
 * (little endian; 0 si no hay fragmentos). Devuelve la longitud (13). El plugin NO lo envia todavia (paso 4, apagado).
 */
static unsigned long gip_build_ack(unsigned char *buf, const struct GipMsgX *m, unsigned long got, unsigned long remaining)
{
	unsigned char fl = (unsigned char)(GIPM_F_SYSTEM | (m->Flags & GIPM_F_EXPANSION));

	buf[0] = GIPM_CMD_ACK;
	buf[1] = fl;
	buf[2] = m->Seq;
	buf[3] = 9;
	buf[4] = 0;
	buf[5] = m->Cmd;
	buf[6] = fl;
	buf[7] = (unsigned char)(got & 0xFF);
	buf[8] = (unsigned char)((got >> 8) & 0xFF);
	buf[9] = 0;
	buf[10] = 0;
	buf[11] = (unsigned char)(remaining & 0xFF);
	buf[12] = (unsigned char)((remaining >> 8) & 0xFF);
	return 13;
}

/* Peticion de Metadata (3.1.5.5.3): 04 20 seq 00. Devuelve la longitud (4). */
static unsigned long gip_build_metadata_req(unsigned char *buf, unsigned char seq)
{
	buf[0] = GIPM_CMD_METADATA;
	buf[1] = GIPM_F_SYSTEM;
	buf[2] = seq;
	buf[3] = 0;
	return 4;
}

/* Hello (3.1.5.5.1): la carga trae DeviceID (8), VID (2) y PID (2). 1 si cabe. */
static int gip_hello(const struct GipMsg *m, unsigned long *vid, unsigned long *pid)
{
	if (!m || m->Cmd != GIPM_CMD_HELLO || m->Len < 12)
		return 0;
	if (vid)
		*vid = (unsigned long)m->Payload[8] | ((unsigned long)m->Payload[9] << 8);
	if (pid)
		*pid = (unsigned long)m->Payload[10] | ((unsigned long)m->Payload[11] << 8);
	return 1;
}

static short gip_s16(const unsigned char *p)
{
	unsigned long v = (unsigned long)p[0] | ((unsigned long)p[1] << 8);

	return (short)(v >= 0x8000UL ? (long)v - 0x10000L : (long)v);
}

static unsigned char gip_trigger(const unsigned char *p)
{
	unsigned long v = ((unsigned long)p[0] | ((unsigned long)p[1] << 8)) & 0x3FFUL; /* 0 a 1023 */

	return (unsigned char)(v >> 2); /* 1023 -> 255 */
}

static short gip_y(short v)
{
#if GIPM_Y_INVERT
	return (short)(v == -32768 ? 32767 : -v);
#else
	return v;
#endif
}

/*
 * Informe de entrada estandar (3.1.5.6.1.1, tabla 57). Carga: [0] botones bajos, [1] botones altos, [2-3] gatillo
 * izquierdo, [4-5] derecho, [6-7] LX, [8-9] LY, [10-11] RX, [12-13] RY. Menos de 14 bytes: se descarta (nunca se lee
 * fuera). Carga mayor (datos de fabricante, extensiones): se usan solo los 14 primeros.
 * Guide no esta aqui (va por 0x07).
 */
static int gip_input(const struct GipMsg *m, struct GipPad *out)
{
	const unsigned char *p;
	unsigned long b = 0;

	if (!m || !out || m->Cmd != GIPM_CMD_INPUT || m->Len < GIPM_INPUT_LEN)
		return 0;
	p = m->Payload;
	if (p[0] & 0x10) b |= GIPM_A;
	if (p[0] & 0x20) b |= GIPM_B;
	if (p[0] & 0x40) b |= GIPM_X;
	if (p[0] & 0x80) b |= GIPM_Y;
	if (p[0] & 0x04) b |= GIPM_START; /* Menu */
	if (p[0] & 0x08) b |= GIPM_BACK;  /* View */
	if (p[1] & 0x01) b |= GIPM_UP;
	if (p[1] & 0x02) b |= GIPM_DOWN;
	if (p[1] & 0x04) b |= GIPM_LEFT;
	if (p[1] & 0x08) b |= GIPM_RIGHT;
	if (p[1] & 0x10) b |= GIPM_LSHOULDER;
	if (p[1] & 0x20) b |= GIPM_RSHOULDER;
	if (p[1] & 0x40) b |= GIPM_LSTICK;
	if (p[1] & 0x80) b |= GIPM_RSTICK;
	out->Buttons = b;
	out->LT = gip_trigger(p + 2);
	out->RT = gip_trigger(p + 4);
	out->LX = gip_s16(p + 6);
	out->LY = gip_y(gip_s16(p + 8));
	out->RX = gip_s16(p + 10);
	out->RY = gip_y(gip_s16(p + 12));
	return 1;
}

/* Guide (0x07). SIN COMPROBAR: el PDF no trae la tabla; segun las notas de la comunidad la carga es [0] bit 0 = pulsado
 * y un codigo de tecla virtual. Aqui basta el bit 0 de la carga. */
static int gip_guide(const struct GipMsg *m, int *down)
{
	if (!m || m->Cmd != GIPM_CMD_GUIDE || m->Len < 1)
		return 0;
	if (down)
		*down = (m->Payload[0] & 0x01) ? 1 : 0;
	return 1;
}

/* Numero de secuencia siguiente: 1 a 255, el 0 esta reservado (2.2.10.3). */
static unsigned char gip_next_seq(unsigned char seq)
{
	return (unsigned char)(seq == 255 ? 1 : seq + 1);
}

/* "Set Device State: Start" (tabla 39): 05 20 seq 01 00. Devuelve la longitud (5). */
static unsigned long gip_build_start(unsigned char *buf, unsigned char seq)
{
	buf[0] = GIPM_CMD_STATE;
	buf[1] = GIPM_F_SYSTEM;
	buf[2] = seq;
	buf[3] = 1;
	buf[4] = GIPM_STATE_START;
	return 5;
}

/*
 * Vibracion (K3c-2): "Direct Motor Command" (MS-GIPUSB 3.1.5.6.1, tabla 56). Paquete 09 00 seq 09 + carga de 9 bytes:
 * [0] 00 (comando), [1] mapa de motores (bit 0 vibracion derecha, bit 1 izquierda, bit 2 impulso derecho, bit 3 izquierdo),
 * [2] impulso izq., [3] impulso der., [4] vibracion izq., [5] vibracion der. (cada nivel 0 a 100 %), [6] duracion en pasos
 * de 10 ms (0 cancela), [7] retardo, [8] repeticiones. SIN COMPROBAR en el mando real.
 * Baja frecuencia (motor grande) -> vibracion izquierda; alta -> derecha. Los motores de impulso (gatillos) no se usan.
 */
#define GIPM_RUMBLE_MAP 0x03
#define GIPM_RUMBLE_MAX_STEPS 255 /* 2,55 s: el maximo de una orden; hay que reenviar antes de que caduque */

/* 0 a 65535 -> 0 a 100 %. */
static unsigned char gip_rumble_pct(unsigned long v16)
{
	if (v16 > 65535UL)
		v16 = 65535UL;
	return (unsigned char)((v16 * 100UL + 32767UL) / 65535UL);
}

/* Orden de vibracion con niveles en % (low = izquierda, high = derecha). Ambos 0: duracion 0 = cancelar. Devuelve la longitud (13). */
static unsigned long gip_build_rumble(unsigned char *buf, unsigned char seq, unsigned char lowPct, unsigned char highPct)
{
	buf[0] = GIPM_CMD_RUMBLE;
	buf[1] = 0;
	buf[2] = seq;
	buf[3] = 9;
	buf[4] = 0;
	buf[5] = GIPM_RUMBLE_MAP;
	buf[6] = 0;
	buf[7] = 0;
	buf[8] = lowPct;
	buf[9] = highPct;
	buf[10] = (unsigned char)((lowPct || highPct) ? GIPM_RUMBLE_MAX_STEPS : 0);
	buf[11] = 0;
	buf[12] = 0;
	return 13;
}

/*
 * 0.3.10: vibracion con los CUATRO motores (cuerpo y gatillos). COMPROBADO en un mando 045e:02d1 con MLGipRaw 1.4 (28.11.2026): la mascara
 * 0x0F con los cuatro niveles hace vibrar todo; con la mascara 0x04 (solo gatillo derecho) NO vibraba, y con 0x0C (los dos gatillos) o 0x0F
 * si. Por eso siempre se manda la mascara 0x0F, como hace xone (que deja los niveles de gatillo a 0 y solo los usa asi). Carga:
 * [0] 00, [1] mascara 0F, [2] impulso izq., [3] impulso der., [4] vibracion izq., [5] vibracion der., [6] duracion, [7] retardo, [8] repeticion.
 * Todos los niveles a 0 = duracion 0 (cancelar).
 */
#define GIPM_RUMBLE_MAP_ALL 0x0F

static unsigned long gip_build_rumble4(unsigned char *buf, unsigned char seq, unsigned char lowPct, unsigned char highPct, unsigned char leftTrigPct,
                                       unsigned char rightTrigPct)
{
	buf[0] = GIPM_CMD_RUMBLE;
	buf[1] = 0;
	buf[2] = seq;
	buf[3] = 9;
	buf[4] = 0;
	buf[5] = GIPM_RUMBLE_MAP_ALL;
	buf[6] = leftTrigPct;
	buf[7] = rightTrigPct;
	buf[8] = lowPct;
	buf[9] = highPct;
	buf[10] = (unsigned char)((lowPct || highPct || leftTrigPct || rightTrigPct) ? GIPM_RUMBLE_MAX_STEPS : 0);
	buf[11] = 0;
	buf[12] = 0;
	return 13;
}

/* ---- LED del boton Xbox (0.3.9) -----------------------------------------------------------------------------------
 * Orden 10 del PDF (3.1.5.5.7): 0A 20 seq 03 | 00 patron intensidad; sin ACK. COMPROBADA en un mando 045e:02d1 con MLGipRaw 1.1: apaga
 * (patron 0), enciende (1), parpadea (2) y cambia de nivel; y el estado QUEDA al soltar el mando (la luz sigue apagada).
 * El plugin solo la usa si existe la variable de entorno MLGIPLED (gip_led_parse); sin ella no se manda nada.
 */
#define GIPM_CMD_LED 0x0A
#define GIPM_LED_OFF 0
#define GIPM_LED_ON 1
#define GIPM_LED_MAXLEVEL 47      /* el PDF da 0 a 47 % */
#define GIPM_LED_RESTORE_LEVEL 20 /* al cerrar: encendido con esta intensidad. NO se sabe cual era la de fabrica: es la que se probo */

static unsigned long gip_build_led(unsigned char *buf, unsigned char seq, unsigned pattern, unsigned level)
{
	buf[0] = GIPM_CMD_LED;
	buf[1] = GIPM_F_SYSTEM;
	buf[2] = seq;
	buf[3] = 3;
	buf[4] = 0;
	buf[5] = (unsigned char)pattern;
	buf[6] = (unsigned char)(level > GIPM_LED_MAXLEVEL ? GIPM_LED_MAXLEVEL : level);
	return 7;
}

/*
 * Valor de MLGIPLED: "off" (cualquier combinacion de mayusculas) = apagado; un numero de 1 a 47 = encendido con esa intensidad.
 * Devuelve 1 y rellena patron/nivel; 0 si no vale (vacio, 0, mayor que 47, o con algo detras): entonces no se toca el LED.
 */
static int gip_led_parse(const char *s, int *pattern, int *level)
{
	unsigned long v = 0;
	unsigned n = 0;

	if (!s || !*s)
		return 0;
	if ((s[0] == 'o' || s[0] == 'O') && (s[1] == 'f' || s[1] == 'F') && (s[2] == 'f' || s[2] == 'F') && !s[3])
	{
		*pattern = GIPM_LED_OFF;
		*level = 0;
		return 1;
	}
	while (s[n] >= '0' && s[n] <= '9' && n < 4)
		v = v * 10 + (unsigned long)(s[n++] - '0');
	if (s[n] || n == 0 || v < 1 || v > GIPM_LED_MAXLEVEL)
		return 0;
	*pattern = GIPM_LED_ON;
	*level = (int)v;
	return 1;
}

/* ---- el estado de un mando ----------------------------------------------------------------------------- */

#define GIPM_ACT_START 0x01   /* hay que enviar Set Device State: Start */
#define GIPM_ACT_ARRIVED 0x02 /* el mando acaba de dar su primer informe: avisar de la llegada */
#define GIPM_ACT_STATE 0x04   /* el estado ha cambiado: entregar (Pad en el GipSlot) */

struct GipSlot
{
	int Active;                        /* ya ha dado un informe de entrada */
	int GuideDown;
	int HaveLast;
	struct GipPad Last;                /* ultimo estado entregado (con Guide) */
	struct GipPad Cur;                 /* estado actual: Cur.Buttons ya lleva Guide */
};

static void gip_slot_init(struct GipSlot *s)
{
	char *p = (char *)s;
	unsigned long i;

	for (i = 0; i < sizeof(*s); i++)
		p[i] = 0;
}

static int gip_pad_same(const struct GipPad *a, const struct GipPad *b)
{
	return a->Buttons == b->Buttons && a->LT == b->LT && a->RT == b->RT && a->LX == b->LX && a->LY == b->LY &&
	       a->RX == b->RX && a->RY == b->RY;
}

/*
 * Aplica un mensaje recibido al mando y dice que hacer (GIPM_ACT_*):
 *   Hello  -> START (cada Hello, hasta que el mando deje de mandarlos: puede haberse perdido el primer Start).
 *   Input  -> el primero da ARRIVED; STATE si es el primero o algo ha cambiado.
 *   Guide  -> STATE si cambia (el bit GIPM_GUIDE se pega en Cur.Buttons).
 * Cualquier otro mensaje se ignora. Un mensaje que pide ACK (GIPM_F_ACME) no recibe ACK: el PDF no trae el formato
 * del Protocol Control y los mensajes que se usan (Hello, entrada) no lo piden (docs/MANDOS_GIP.md 3.2).
 */
static unsigned long gip_slot_msg(struct GipSlot *s, const struct GipMsg *m)
{
	unsigned long act = 0;
	struct GipPad pad;
	int down;

	if (m->Cmd == GIPM_CMD_HELLO)
		return GIPM_ACT_START;
	if (m->Cmd == GIPM_CMD_INPUT && gip_input(m, &pad))
	{
		if (!s->Active)
		{
			s->Active = 1;
			act |= GIPM_ACT_ARRIVED;
		}
		if (s->GuideDown)
			pad.Buttons |= GIPM_GUIDE;
		if (!s->HaveLast || !gip_pad_same(&pad, &s->Last))
			act |= GIPM_ACT_STATE;
		s->Cur = pad;
		s->Last = pad;
		s->HaveLast = 1;
		return act;
	}
	if (m->Cmd == GIPM_CMD_GUIDE && gip_guide(m, &down))
	{
		if (down == s->GuideDown)
			return 0;
		s->GuideDown = down;
		if (!s->HaveLast)
			return 0; /* aun sin informe: el Guide se pega con el primero */
		if (down)
			s->Cur.Buttons |= GIPM_GUIDE;
		else
			s->Cur.Buttons &= ~GIPM_GUIDE;
		s->Last = s->Cur;
		return GIPM_ACT_STATE;
	}
	return 0;
}

#endif /* GIP_MAP_H */
