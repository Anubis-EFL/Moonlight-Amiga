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
 * mlxml.h - extraccion de etiquetas de un XML plano (puro).
 * apartado 2: NO es un analizador XML general.
 */
#ifndef ML_XML_H
#define ML_XML_H

/*
 * Copia a out el texto de la primera <tag>...</tag> (con las entidades
 * &amp; &lt; &gt; &quot; &apos; decodificadas). Devuelve 1 si existe, 0 si no
 * (out queda vacio). Si no cabe, se trunca (siempre termina en NUL).
 * Solo reconoce etiquetas sin atributos propios: <tag> exacto.
 */
int ML_XmlTag(const char *xml, const char *tag, char *out, int outSize);

/*
 * Copia src[0..n) a out decodificando &amp; &lt; &gt; &quot; &apos; (las numericas no).
 * Termina siempre en NUL; si no cabe, trunca.
 */
void ML_XmlUnescape(const char *src, int n, char *out, int outSize);

/*
 * Recorre bloques <tag>...</tag> repetidos. *pos empieza en NULL (= al principio de xml) y avanza
 * justo despues de </tag>. Copia a out el INTERIOR sin decodificar (para buscar dentro con ML_XmlTag).
 * Devuelve 1 si copio un bloque, 0 si no quedan (o <tag> sin </tag>), -1 si el bloque no cabe en
 * outSize (out queda vacio y *pos avanza igualmente). Sin atributos y sin anidar la misma etiqueta.
 */
int ML_XmlNext(const char *xml, const char *tag, const char **pos, char *out, int outSize);

/*
 * Copia el valor del atributo attr de la primera etiqueta <tag ...>.
 * Devuelve 1 si existe, 0 si no.
 */
int ML_XmlAttr(const char *xml, const char *tag, const char *attr, char *out, int outSize);

#endif
