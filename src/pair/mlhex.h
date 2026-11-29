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
 * mlhex.h - paso a hexadecimal y vuelta (paso I1).
 *
 * El emparejamiento de GameStream/Sunshine manda todo en hexadecimal dentro de
 * la URL: la sal, el certificado, los desafios, las firmas. Estas dos funciones
 * son codigo puro (no tocan el sistema) y las prueba "hostpair" en el PC.
 *
 */
#ifndef ML_HEX_H
#define ML_HEX_H

/*
 * ML_BytesToHex - escribe 'len' bytes como 2*len caracteres hexadecimales
 * en minuscula, mas el NUL final. 'out' debe tener sitio para 2*len+1.
 * Sunshine acepta mayusculas y minusculas; Moonlight Embedded usa minuscula
 * ("%02x"), y aqui se hace igual.
 */
void ML_BytesToHex(const unsigned char *in, int len, char *out);

/*
 * ML_HexToBytes - lee 'hexLen' caracteres hexadecimales (mayuscula o
 * minuscula) y escribe hexLen/2 bytes en 'out'.
 * Devuelve el numero de bytes, o -1 si hexLen es impar, si hay un caracter que
 * no es hexadecimal o si no caben en 'outMax'. (Moonlight Embedded usa sscanf
 * y no comprueba nada: un servidor que mande basura le deja datos sin
 * inicializar. Aqui se rechaza.)
 */
int ML_HexToBytes(const char *hex, int hexLen, unsigned char *out, int outMax);

#endif /* ML_HEX_H */
