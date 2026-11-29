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
 * moonlight/types.h - lo que comparten el programa y todos sus plugins:
 * la version de la API, los codigos de error, los codecs, las clases de
 * plugin y la ficha con la que un plugin se presenta.
 *
 * Este fichero es parte de la API de plugins, definida en
 * docs/API_PLUGINS.md. La API tiene su propio numero (ML_API_MAJOR.MINOR),
 * independiente del de la version del programa: una version nueva del
 * programa NO cambia nada de aqui. Lo que hay en este fichero solo crece
 * por el final; nunca se renumera, se mueve ni se cambia de significado.
 *
 * Estado: API 1.0, propuesta pendiente de congelar (ver "Congelacion" en
 * docs/API_PLUGINS.md).
 */
#ifndef MOONLIGHT_TYPES_H
#define MOONLIGHT_TYPES_H

#include <exec/types.h>
#include <utility/tagitem.h>

/* ---- Version de la API de plugins ------------------------------------------- */

/*
 * MAJOR identifica la generacion de la API. Un plugin con otro MAJOR no se
 * carga. Solo cambia si la API se rompe, y no esta previsto que ocurra.
 *
 * MINOR cuenta las ampliaciones dentro de un MAJOR: funciones nuevas al final
 * de la tabla, campos nuevos al final de una estructura, etiquetas nuevas.
 * Un plugin de MINOR bajo funciona con un programa de MINOR alto, y al reves.
 */
#define ML_API_MAJOR 1
#define ML_API_MINOR 31

/* ---- Errores: 0 es correcto, los errores son negativos --------------------- */

#define ML_OK 0
#define MLERR_NOMEM -1        /* falta memoria del Amiga */
#define MLERR_BADPARAM -2     /* un argumento o una etiqueta no vale */
#define MLERR_UNSUPPORTED -3  /* el plugin no sabe hacer lo pedido (codec, tamano, canales, atributo) */
#define MLERR_NODEVICE -4     /* falta una biblioteca, un dispositivo o el hardware */
#define MLERR_STREAM -5       /* los datos recibidos no se pueden decodificar */
#define MLERR_NEEDKEYFRAME -6 /* se ha perdido la referencia: hay que pedir un fotograma clave */
#define MLERR_TRANSPORT -7    /* ha fallado el enlace con el hardware */
#define MLERR_BADSTATE -8     /* llamada fuera de orden */
#define MLERR_API -9          /* el plugin es de otra generacion de la API (otro MAJOR) */
#define MLERR_IO -10          /* error de lectura o escritura de un fichero */
/* Los codigos nuevos se anaden con el numero siguiente; ninguno se reutiliza. */

/* ---- Codecs de video -------------------------------------------------------- */

/*
 * Los numeros son del proyecto, no los de Moonlight ni los de
 * videocodec.library: cada adaptador traduce a los suyos.
 */
#define MLCODEC_NONE 0
#define MLCODEC_H264 1
#define MLCODEC_H265 2 /* previsto: lo dara el plugin de video cuando haya decodificador */
#define MLCODEC_AV1 3  /* reservado */

/* El bit de un codec en una mascara: MLCODEC_MASK(MLCODEC_H264) | MLCODEC_MASK(MLCODEC_H265) */
#define MLCODEC_MASK(c) (1UL << (c))

/* ---- Clases de plugin ------------------------------------------------------- */

/* Lo que hace un plugin. Va en MLPlugInfo.Kind. */
#define MLMK_Video 1 /* decodifica y muestra el video */
#define MLMK_Audio 2 /* decodifica y reproduce el audio */
#define MLMK_Input 3 /* recoge teclado y raton */
#define MLMK_Gui 4   /* la interfaz grafica, en un sabor */
#define MLMK_Pad 5   /* mandos (0.1.109, API 1.13): misma tabla y etiquetas que MLMK_Input, pero clase aparte para que no compitan (docs/MANDOS.md 3.7) */

/* ---- Donde estan los plugins -------------------------------------------------- */

/*
 * Todos los plugins viven en un solo cajon, dentro del cajon del programa, y
 * todos llevan la misma extension. Que clase es cada uno lo dice su ficha
 * (MLPlugInfo.Kind), no su nombre.
 */
#define ML_PLUG_DRAWER "PROGDIR:Plugins"
#define ML_PLUG_SUFFIX ".mlplug"

/* ---- Estructuras que pueden crecer ---------------------------------------------- */

/*
 * TRUE si una estructura cuyo campo Size vale @size contiene @field.
 * Las estructuras que empiezan por Size pueden crecer por el final: quien
 * las lee comprueba antes de tocar un campo que otra version puede no tener.
 *   if (ML_HAS_FIELD(info.Size, struct MLPlugInfo, Priority)) ...
 */
#define ML_HAS_FIELD(size, type, field) \
	((ULONG)(size) >= (ULONG)&((type *)0)->field + (ULONG)sizeof(((type *)0)->field))

/* ---- La ficha de un plugin ------------------------------------------------------- */

/* Valor de MLPlugInfo.Magic: 'MLPL'. Distingue un plugin de cualquier otra biblioteca. */
#define ML_PLUG_MAGIC 0x4D4C504CUL

/*
 * La ficha de un plugin. La rellena la funcion GetInfo de cada clase
 * (MLV_GetInfo, MLA_GetInfo, MLI_GetInfo, MLG_GetInfo), que es la primera de
 * la tabla de todo plugin. Es lo unico que el programa lee de un plugin
 * antes de decidir si lo usa.
 */
struct MLPlugInfo
{
	ULONG Size;            /* ponerlo a sizeof(struct MLPlugInfo) antes de llamar */
	ULONG Magic;           /* ML_PLUG_MAGIC */
	ULONG ApiMajor;        /* ML_API_MAJOR con el que se compilo el plugin */
	ULONG ApiMinor;        /* ML_API_MINOR con el que se compilo el plugin */
	ULONG Kind;            /* MLMK_* */
	UBYTE Name[32];        /* nombre corto, el que se guarda en las preferencias: "videocodec" */
	UBYTE Description[80]; /* una linea para mostrar al usuario */
	LONG Priority;         /* entre varios plugins validos gana el mayor: 50 hardware, 0 software */
};

#define ML_PRIORITY_HARDWARE 50
#define ML_PRIORITY_SOFTWARE 0

/* ---- Etiquetas comunes a todas las clases ------------------------------------------ */

/*
 * Cada clase tiene su propio rango de etiquetas (MLVA_, MLAA_, MLIA_, MLGA_);
 * las que significan lo mismo en todas estan aqui. Una etiqueta ya publicada
 * nunca cambia de numero ni de significado.
 */
#define MLPA_Base (TAG_USER | 0x4D4C0000UL) /* 'ML' */

#define MLPA_ErrorPtr (MLPA_Base + 1) /* LONG *: en la apertura, recibe el MLERR_* si falla */

/*
 * Contrato comun de todas las clases (API 1.30, docs/SISTEMA_PLUGINS.md). Todo es OPCIONAL: un plugin que no conoce una
 * etiqueta la ignora (si se le pasa en la apertura) o responde MLERR_UNSUPPORTED (si se le consulta con GetAttr), y el programa
 * lo trata como "sin dato". El programa comprueba ApiMinor >= 30 antes de fiarse de ellas.
 */
#define MLPA_SigUsed (MLPA_Base + 2)     /* GetAttr, ULONG: senales que reserva en la tarea que llama a Open (C1) */
#define MLPA_Threading (MLPA_Base + 3)   /* GetAttr, ULONG: MLPT_*: desde que tareas se pueden llamar sus funciones (C2) */
#define MLPA_TaskPri (MLPA_Base + 4)     /* apertura, LONG: prioridad base que propone el programa para los procesos del plugin (C4) */
#define MLPA_TaskStack (MLPA_Base + 5)   /* apertura, ULONG: pila minima en bytes que propone el programa para esos procesos (C4) */
#define MLPA_TaskInfo (MLPA_Base + 6)    /* GetAttr, ULONG = STRPTR: texto "nombre pri pila" de cada proceso propio, para el registro (C4) */
#define MLPA_Health (MLPA_Base + 7)      /* GetAttr, ULONG: MLPH_*: estado del plugin, consultado por el programa en su vuelta (C5) */
#define MLPA_HealthText (MLPA_Base + 8)  /* GetAttr, ULONG = STRPTR: motivo breve de un estado distinto de MLPH_OK (C5) */

/* Valores de MLPA_Threading: lo que dice cual de las ataduras de recurso-a-tarea que documenta el sistema tiene el plugin (C2). */
#define MLPT_OPENER 0   /* solo desde la tarea que hizo Open (valor por omision si el plugin no lo declara) */
#define MLPT_FIXED 1    /* una sola tarea, siempre la misma, que puede no ser la que abrio */
#define MLPT_PER_TASK 2 /* cualquier tarea, registrandose antes y despues (en la red, ThreadEnter/ThreadLeave) */
#define MLPT_ANY 3      /* cualquier tarea a la vez, sin registrarse: el plugin protege su estado con semaforos */

/* Valores de MLPA_Health. */
#define MLPH_OK 0       /* bien */
#define MLPH_DEGRADED 1 /* degradado (en la red: perdida de paquetes) */
#define MLPH_DOWN 2     /* caido */

#endif /* MOONLIGHT_TYPES_H */
