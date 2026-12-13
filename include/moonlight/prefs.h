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
 * moonlight/prefs.h - las preferencias de Moonlight, tal como las ven el
 * programa y los plugins de interfaz grafica.
 *
 * Las preferencias son del programa: el las define, las lee, las comprueba
 * y las guarda (no hay una biblioteca aparte para eso). Lo que este fichero
 * fija es la FORMA en que el programa se las ensena a un plugin de interfaz
 * (<nombre>.mlplug) para que el usuario las edite:
 *
 *   - una tabla de descripciones (struct MLPrefDesc): nombre, tipo, limites
 *     y valor por omision de cada preferencia;
 *   - una tabla de valores (struct MLPrefValue), una copia de trabajo que el
 *     plugin modifica;
 *   - las dos juntas en un struct MLPrefSet.
 *
 * Un plugin de interfaz no necesita conocer las preferencias de antemano:
 * recorre la tabla y crea un control por cada una segun su tipo. Por eso se
 * puede escribir otro "sabor" (MUI, ReAction, ClassAct...) sin tocar el
 * programa, y anadir una preferencia sin tocar los plugins.
 *
 * La lista de preferencias y el formato del fichero estan en
 * docs/PREFERENCIAS.md. API de plugins 1.0 (docs/API_PLUGINS.md).
 */
#ifndef MOONLIGHT_PREFS_H
#define MOONLIGHT_PREFS_H

#include <moonlight/types.h>

/* Donde vive el fichero: ENV: es el que se usa, ENVARC: el que sobrevive al reinicio. */
#define MLP_FILE_ENV "ENV:Moonlight/Moonlight.prefs"
#define MLP_FILE_ENVARC "ENVARC:Moonlight/Moonlight.prefs"

/* ---- Tipos de preferencia (MLPrefDesc.Type) ------------------------------------ */

#define MLPT_Number 1 /* un LONG entre Min y Max */
#define MLPT_Bool 2   /* un LONG que vale 0 o 1 */
#define MLPT_Choice 3 /* un LONG, uno de los valores de MLPrefDesc.Choices */
#define MLPT_String 4 /* un texto de hasta MaxLength caracteres */

/* Grupos, para que una interfaz reparta las preferencias en paginas (MLPrefDesc.Group). */
#define MLPG_Host 1    /* a que ordenador conectarse */
#define MLPG_Video 2
#define MLPG_Audio 3
#define MLPG_Input 4
#define MLPG_Network 5
#define MLPG_Modules 6 /* que plugins usar */
#define MLPG_Misc 7

/* Una opcion de una preferencia de tipo MLPT_Choice. */
struct MLPrefChoice
{
	LONG Value;         /* lo que se guarda */
	CONST_STRPTR Label; /* nombre para el fichero y la linea de ordenes: "h264" */
};

/* La descripcion de una preferencia. La tabla es del programa y no cambia mientras se edita. */
struct MLPrefDesc
{
	ULONG Size;                         /* sizeof(struct MLPrefDesc) con el que se compilo el programa */
	ULONG Id;                           /* MLPID_* */
	ULONG Type;                         /* MLPT_* */
	ULONG Group;                        /* MLPG_* */
	CONST_STRPTR Name;                  /* nombre estable, en ASCII: "video.width"; la clave para buscar el texto traducido */
	LONG Min, Max;                      /* MLPT_Number: limites, ambos incluidos */
	LONG Default;                       /* MLPT_Number, Bool y Choice: valor por omision */
	CONST_STRPTR DefaultString;         /* MLPT_String: valor por omision */
	ULONG MaxLength;                    /* MLPT_String: longitud maxima sin contar el cero final */
	const struct MLPrefChoice *Choices; /* MLPT_Choice: las opciones */
	ULONG NumChoices;                   /* MLPT_Choice: cuantas son */
	/*
	 * MLPT_String: valores que el programa propone, o NULL. Lista de punteros
	 * terminada en NULL. La usa para ofrecer los plugins encontrados en disco
	 * ("ahi", "paula"...); el usuario puede escribir otro valor.
	 */
	const CONST_STRPTR *Suggestions;
	/*
	 * 0.1.110 (API 1.14), AL FINAL: quien lea estos campos comprueba antes ML_HAS_FIELD(d->Size, struct MLPrefDesc, PluginKind);
	 * si no estan, la preferencia es un texto normal (docs/PREFERENCIAS.md 4b).
	 */
	ULONG Flags;      /* MLPF_* */
	ULONG PluginKind; /* con MLPF_PluginList: la clase MLMK_* cuyos plugins se ofrecen */
};

/* MLPrefDesc.Flags */
#define MLPF_PluginList 1UL /* MLPT_String: el valor se ELIGE de Suggestions mas "auto" (y "off" si MLPF_AllowOff); no se escribe */
#define MLPF_AllowOff 2UL   /* con MLPF_PluginList: "off" (ninguno) es un valor valido */

/* Palabras reservadas de las preferencias de plugin: ningun plugin puede llamarse asi. */
#define MLP_PLUGIN_AUTO "auto" /* el de mayor prioridad de la clase */
#define MLP_PLUGIN_OFF "off"   /* ninguno ("none" se entiende igual) */

/* El valor de una preferencia en la copia de trabajo. */
struct MLPrefValue
{
	LONG Number;   /* MLPT_Number, Bool y Choice */
	STRPTR String; /* MLPT_String: un bufer de MaxLength + 1 bytes que el plugin puede reescribir; NULL en los demas tipos */
};

/*
 * Lo que recibe un plugin de interfaz: Descs[i] describe a Values[i].
 * El plugin cambia Values y nada mas; no guarda ningun puntero al volver.
 */
struct MLPrefSet
{
	ULONG Size;                      /* sizeof(struct MLPrefSet) */
	ULONG Count;                     /* cuantas preferencias hay */
	ULONG DescSize;                  /* bytes entre una descripcion y la siguiente: asi la tabla puede crecer */
	const struct MLPrefDesc *Descs;  /* la primera descripcion */
	struct MLPrefValue *Values;      /* Count valores */
};

/* La descripcion numero @i de un juego, respetando DescSize. */
#define MLP_DESC(set, i) ((const struct MLPrefDesc *)((const UBYTE *)(set)->Descs + (ULONG)(i) * (set)->DescSize))

/* ---- Identificadores de preferencia --------------------------------------------- */

/*
 * Un numero por preferencia. Es lo que se escribe en el fichero, asi que un
 * numero publicado no cambia nunca de significado; las preferencias nuevas
 * toman numeros nuevos. Entre corchetes, tipo y valor por omision.
 */

/* Grupo MLPG_Host */
#define MLPID_HostAddress 1 /* [texto ""] nombre o direccion IP del ordenador */
#define MLPID_HostPort 2    /* [numero 47989] puerto HTTP del servidor */
#define MLPID_App 3         /* [texto "Desktop"] aplicacion que se pide al servidor */

/* Grupo MLPG_Video */
#define MLPID_VideoWidth 10      /* [numero 1920 desde la 0.1.165; antes 1280] ancho del flujo */
#define MLPID_VideoHeight 11     /* [numero 1080 desde la 0.1.165; antes 720] alto del flujo */
#define MLPID_VideoFps 12        /* [numero 60 desde la 0.1.165; antes 30] fotogramas por segundo */
#define MLPID_VideoBitrate 13    /* [numero 0] kbit/s; 0 = segun tamano y fotogramas */
#define MLPID_VideoCodec 14      /* [opcion auto] MLPV_Codec* */
#define MLPID_VideoDisplayID 15  /* [numero -1] ModeID de la pantalla; -1 = el que mejor encaje */
#define MLPID_VideoWindowed 16   /* [bool 0] en ventana en lugar de pantalla propia */
#define MLPID_VideoKeepAspect 17 /* [bool 1] conservar la proporcion */
#define MLPID_VideoDepth 18      /* [opcion 32 desde la 0.1.165; antes 16] bits por pixel de la pantalla: 16 o 32 (0.1.73) */
#define MLPID_VideoLowLatency 19 /* [bool 1] baja latencia del decodificador: sin B-frames, sin cola larga (0.1.89) */

/* Grupo MLPG_Video, numero aparte: la decena 10-19 esta llena y la 20-25 es de audio (la tabla lleva el grupo, no se deduce del numero) */
#define MLPID_VideoPacing 70 /* [bool 1] cola de presentacion de una imagen por refresco (0.1.94); activada por omision desde la 0.1.95 */

/* Grupo MLPG_Audio */
#define MLPID_AudioChannels 20    /* [opcion 2] 2, 6 u 8 canales */
#define MLPID_AudioAHIMode 21     /* [opcion 0] salida por AHI: UNIDAD de AHI, 0 a 3 (audio.ahiunit; hasta la 0.1.109 audio.ahimode, numero) */
#define MLPID_AudioPlayOnHost 22  /* [bool 0] el sonido suena en el ordenador y no se envia */
#define MLPID_AudioVolume 23      /* [numero 100] 0 a 100 */
#define MLPID_AudioOutputRate 24  /* [numero 0] frecuencia de salida en Hz; 0 = la mejor que de la salida elegida */
#define MLPID_AudioHighQuality 25 /* [bool 0] audio nativo: 14 bits uniendo canales en lugar de 8 bits */
#define MLPID_AudioAHISwap 26     /* [bool 0] solo AHI (0.4.2, audio.ahiswap): intercambia el canal izquierdo y el derecho */

/* Grupo MLPG_Input */
#define MLPID_InputViewOnly 30  /* [bool 0] no enviar teclado, raton ni mandos */
#define MLPID_InputGrabMouse 31 /* [bool 1] capturar el raton */
#define MLPID_InputPadDead 33   /* [numero 8] 0 a 50: % del recorrido de las palancas que se ignora (zona muerta radial, 0 = ninguna; 0.1.107, docs/MANDOS.md 3.3.1) */
#define MLPID_InputPadStick 32  /* [opcion dpad] MLPV_PadStick*: a donde va la direccion de un mando sin palanca analogica (0.1.97, docs/MANDOS.md 3.3) */

/* Grupo MLPG_Network */
#define MLPID_NetPacketSize 40 /* [numero 1392] tamano maximo de paquete, menor que la MTU */
#define MLPID_NetRemote 41     /* [opcion auto] MLPV_Remote*: ajustes para Internet o red local */
#define MLPID_NetDiscover 42   /* [bool 1] buscar servidores en la red al abrir la ventana principal y comprobar su estado (0.1.121) */

/* Grupo MLPG_Modules: el nombre corto del plugin (MLPlugInfo.Name); "" = el de mayor prioridad */
#define MLPID_ModuleVideo 50 /* [texto ""] */
#define MLPID_ModuleAudio 51 /* [texto "paula" desde la 0.1.165; antes "auto"] "ahi" o "paula": por donde sale el sonido */
#define MLPID_ModuleInput 52 /* [texto ""] */
#define MLPID_ModuleGui 53   /* [texto ""] el sabor de la interfaz: "mui", "reaction"... */
#define MLPID_ModulePad 54   /* [texto ""] plugin de mandos ("lowlevel"); vacio = sin mandos (0.1.97, docs/MANDOS.md 3.1) */

/* Grupo MLPG_Misc */
#define MLPID_KeyDir 60        /* [texto "ENVARC:Moonlight/keys"] donde se guardan las claves del emparejamiento */
#define MLPID_QuitAppAfter 61  /* [bool 0] cerrar la aplicacion en el servidor al salir */
#define MLPID_OptimizeGame 62  /* [bool 1] dejar que el servidor ajuste el juego al flujo */
#define MLPID_Verbose 63       /* [numero 0] 0 callado, 1 informativo, 2 depuracion */
#define MLPID_ShowStats 64     /* [bool 0] mostrar las estadisticas al salir */
#define MLPID_StatsOverlay 72  /* [bool 0] overlay de estadisticas sobre el video al empezar (0.1.227); en la sesion se enciende y apaga con Ctrl+Alt+Mayus+S */
#define MLPID_QuickPrefs 71    /* [bool 1] la zona de preferencias rapidas de la ventana principal (0.1.165) */
#define MLPID_PriAudio 73      /* [numero 4 desde la 0.1.296; antes 3] prioridad de las tareas de audio de la sesion (exec: -5 a 10; 0.1.296) */
#define MLPID_PriVideo 74      /* [numero 3 desde la 0.1.296; antes 2] prioridad de las tareas de video y red de la sesion (-5 a 10; 0.1.296) */
#define MLPID_PriMain 75       /* [numero 3 desde la 0.1.296; antes 2] prioridad de la tarea principal mientras hay sesion: entrega los fotogramas a videocodec, lleva los pulsos y atiende la ventana (-5 a 10; 0.1.296) */
#define MLPID_ConnWarn 76      /* [bool 1] aviso de "mala conexion" durante el stream (linea roja sobre el video y ventana de aviso); mismo alcance que la opcion de avisos de conexion de moonlight-qt: solo apaga el aviso reversible, el de corte no se puede apagar (0.3.1) */
#define MLPID_LogLevel 77      /* [opcion 0] MLPV_Log*: registro MLStream.log de la sesion; apagado por omision (0.3.41, docs/PREFERENCIAS.md) */
#define MLPID_ArtDir 65        /* [texto "ENVARC:Moonlight/Art"] donde se guardan las miniaturas de las aplicaciones (0.1.122) */

/* Valores de MLPID_VideoCodec */
#define MLPV_CodecAuto 0 /* el mejor: H.265 si el servidor y el plugin de video lo ofrecen, y si no H.264 (0.4; antes de la 0.4 era siempre H.264) */
#define MLPV_CodecH264 1
#define MLPV_CodecH265 2 /* pide H.265 si el servidor y el plugin de video lo ofrecen; si no, H.264 con un aviso (0.3.41; 0.4: tambien sobre el video) */

/* Valores de MLPID_LogLevel (0.3.41) */
#define MLPV_LogOff 0    /* no se escribe MLStream.log */
#define MLPV_LogEvents 1 /* eventos y errores: todo salvo la linea de cada segundo */
#define MLPV_LogAll 2    /* todo, con la linea de cada segundo (latido) */

/* Valores de MLPID_InputPadStick */
#define MLPV_PadStickDpad 0 /* la direccion va solo a la cruceta */
#define MLPV_PadStickLeft 1 /* va solo a la palanca izquierda */
#define MLPV_PadStickBoth 2 /* va a las dos */

/* Valores de MLPID_NetRemote */
#define MLPV_RemoteAuto 0
#define MLPV_RemoteNo 1
#define MLPV_RemoteYes 2

#endif /* MOONLIGHT_PREFS_H */
