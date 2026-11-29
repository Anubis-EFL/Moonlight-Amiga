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
 * in_keymap.c - la tabla que traduce un rawkey de Amiga al codigo de tecla
 * virtual de Windows (VK_*), que es la numeracion del protocolo de GameStream.
 *
 * La traduccion es POR POSICION de la tecla, no por caracter: se parte de la
 * disposicion fisica de un teclado de Amiga (ANSI/ISO) y se da el VK de esa
 * posicion en un teclado de Windows. El servidor aplica su propia
 * distribucion, asi que una keymap espanola en el Amiga no cambia nada.
 * Las teclas de las que no hay VK equivalente se quedan a 0 y se descartan.
 *
 * Las filas marcadas "(sin comprobar)" son las de los teclados USB / Amiga OS
 * 3.2 (F11, F12, Insert, Inicio...). No he podido confirmar sus numeros: se
 * ajustan viendo lo que imprime MLInput. Los 0x00 a 0x67
 * clasicos son los del RKM.
 *
 * Este fichero no llama a nada del sistema.
 *
 * SIN PROBAR en el Amiga.
 */
#include <exec/types.h>

#include "in_internal.h"

/* Indice = rawkey (0x00 a 0x7F). 0 = sin traduccion. */
static const UBYTE vk_of_raw[128] = {
	0xC0, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, /* 00=` ~  (VK_OEM_3), 01=cifra 1, 02=cifra 2, 03=cifra 3, 04=cifra 4, 05=cifra 5, 06=cifra 6, 07=cifra 7 */
	0x38, 0x39, 0x30, 0xBD, 0xBB, 0xDC, 0x00, 0x60, /* 08=cifra 8, 09=cifra 9, 0A=cifra 0, 0B=- _  (VK_OEM_MINUS), 0C== +  (VK_OEM_PLUS), 0D=\ |  (VK_OEM_5), 0F=teclado numerico 0 */
	0x51, 0x57, 0x45, 0x52, 0x54, 0x59, 0x55, 0x49, /* 10=letra Q, 11=letra W, 12=letra E, 13=letra R, 14=letra T, 15=letra Y, 16=letra U, 17=letra I */
	0x4F, 0x50, 0xDB, 0xDD, 0x00, 0x61, 0x62, 0x63, /* 18=letra O, 19=letra P, 1A=[ {  (VK_OEM_4), 1B=] }  (VK_OEM_6), 1D=numerico 1, 1E=numerico 2, 1F=numerico 3 */
	0x41, 0x53, 0x44, 0x46, 0x47, 0x48, 0x4A, 0x4B, /* 20=letra A, 21=letra S, 22=letra D, 23=letra F, 24=letra G, 25=letra H, 26=letra J, 27=letra K */
	0x4C, 0xBA, 0xDE, 0xDC, 0x00, 0x64, 0x65, 0x66, /* 28=letra L, 29=; :  (VK_OEM_1), 2A=' "  (VK_OEM_7), 2B=# ~ de los teclados ISO (junto a Intro), 2D=numerico 4, 2E=numerico 5, 2F=numerico 6 */
	0xE2, 0x5A, 0x58, 0x43, 0x56, 0x42, 0x4E, 0x4D, /* 30=< > de los teclados ISO (VK_OEM_102), 31=letra Z, 32=letra X, 33=letra C, 34=letra V, 35=letra B, 36=letra N, 37=letra M */
	0xBC, 0xBE, 0xBF, 0x00, 0x6E, 0x67, 0x68, 0x69, /* 38=, <  (VK_OEM_COMMA), 39=. >  (VK_OEM_PERIOD), 3A=/ ?  (VK_OEM_2), 3C=numerico . (VK_DECIMAL), 3D=numerico 7, 3E=numerico 8, 3F=numerico 9 */
	0x20, 0x08, 0x09, 0x0D, 0x0D, 0x1B, 0x2E, 0x2D, /* 40=espacio, 41=retroceso, 42=tabulador, 43=Intro del teclado numerico, 44=Return, 45=Esc, 46=Del (VK_DELETE), 47=Insert (sin comprobar) */
	0x21, 0x22, 0x6D, 0x7A, 0x26, 0x28, 0x27, 0x25, /* 48=Re Pag (sin comprobar), 49=Av Pag (sin comprobar), 4A=numerico - (VK_SUBTRACT), 4B=F11 (sin comprobar), 4C=cursor arriba, 4D=cursor abajo, 4E=cursor derecha, 4F=cursor izquierda */
	0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, /* 50=F1, 51=F2, 52=F3, 53=F4, 54=F5, 55=F6, 56=F7, 57=F8 */
	0x78, 0x79, 0x90, 0x91, 0x6F, 0x6A, 0x6B, 0x2F, /* 58=F9, 59=F10, 5A=numerico ( : se usa como Bloq Num, 5B=numerico ) : se usa como Bloq Despl, 5C=numerico / (VK_DIVIDE), 5D=numerico * (VK_MULTIPLY), 5E=numerico + (VK_ADD), 5F=Help (VK_HELP) */
	0xA0, 0xA1, 0x14, 0xA2, 0xA4, 0xA5, 0x5B, 0x5C, /* 60=Mayus izquierda, 61=Mayus derecha, 62=Bloq Mayus, 63=Ctrl, 64=Alt izquierda, 65=Alt derecha, 66=Amiga izquierda -> Windows izquierda, 67=Amiga derecha -> Windows derecha */
	0x00, 0x00, 0x00, 0x5D, 0x2C, 0x00, 0x13, 0x7B, /* 6B=Menu (sin comprobar), 6C=Impr Pant (sin comprobar), 6E=Pausa (sin comprobar), 6F=F12 (sin comprobar) */
	0x24, 0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 70=Inicio (sin comprobar), 71=Fin (sin comprobar) */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* (sin teclas) */
};

/* El VK de un rawkey (sin el bit de "sube"), o 0 si no se traduce. */
UBYTE in_vk_from_raw(UBYTE raw)
{
	return raw < 128 ? vk_of_raw[raw] : 0;
}
