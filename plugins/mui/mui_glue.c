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
 * mui_glue.c - las funciones de apoyo de MUI que en otros compiladores
 * vienen de amiga.lib: crear objetos con argumentos variables y llamar a un
 * metodo. Escritas aqui para no enlazar nada estaticamente.
 *
 * El truco: en la pila de 68k los argumentos variables ocupan posiciones
 * consecutivas de 4 bytes, es decir, ya son un vector de TagItem
 * (etiqueta, valor, etiqueta, valor... TAG_DONE). Se pasa la direccion del
 * primer argumento variable como si fuera la lista de etiquetas.
 *
 * SIN PROBAR con vbcc (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <utility/tagitem.h>
#include <intuition/classes.h>
#include <intuition/intuition.h>
#include <proto/intuition.h>

#include "mui_calls.h"

Object *MUI_NewObject(CONST_STRPTR classname, ULONG tag1, ...)
{
	return MUI_NewObjectA(classname, (struct TagItem *)&tag1);
}

Object *MUI_MakeObject(LONG type, ...)
{
	/* los argumentos siguen a "type" en la pila */
	return MUI_MakeObjectA(type, (ULONG *)((UBYTE *)&type + sizeof(LONG)));
}

/*
 * Llamar a un metodo: el objeto es una instancia de una clase BOOPSI y la
 * clase tiene un Hook cuyo h_Entry recibe (hook A0, objeto A2, mensaje A1).
 * El mensaje es el propio numero de metodo seguido de sus argumentos, que
 * son otra vez consecutivos en la pila.
 */
typedef ULONG (*MLHookFunc)(__reg("a0") struct Hook *hook, __reg("a2") Object *obj, __reg("a1") APTR msg);

ULONG ML_DoMethod(Object *obj, ULONG method, ...)
{
	struct Hook *hook;

	if (!obj)
		return 0;
	hook = (struct Hook *)OCLASS(obj);
	return ((MLHookFunc)hook->h_Entry)(hook, obj, &method);
}

void ML_Set(Object *obj, ULONG attr, ULONG value)
{
	struct TagItem tags[2];

	tags[0].ti_Tag = attr;
	tags[0].ti_Data = value;
	tags[1].ti_Tag = TAG_DONE;
	tags[1].ti_Data = 0;
	SetAttrsA(obj, tags);
}

ULONG ML_Get(Object *obj, ULONG attr)
{
	ULONG value = 0;

	GetAttr(attr, obj, &value);
	return value;
}
