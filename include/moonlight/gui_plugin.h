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
 * moonlight/gui_plugin.h - interfaz de un plugin de interfaz grafica
 * (<nombre>.mlplug): un "sabor" de la interfaz.
 *
 * El programa no lleva interfaz grafica dentro. Cuando necesita una (editar
 * las preferencias, ensenar un aviso) carga un plugin de esta clase y le
 * pide el trabajo. Cada sabor es un plugin: mui.mlplug usa MUI, otro puede
 * usar ReAction, ClassAct o GadTools. El usuario elige el sabor en las
 * preferencias (MLPID_ModuleGui) y cambiar de sabor es instalar otro fichero.
 *
 * Reparto del trabajo:
 *
 *   El programa   define las preferencias, las lee del disco, las comprueba
 *                 y las guarda. Sabe que significa cada una.
 *   El plugin     dibuja los controles, deja que el usuario cambie los
 *                 valores dentro de los limites de cada descripcion, y dice
 *                 con que boton se cerro la ventana. No toca el disco ni
 *                 sabe que hace el programa con los valores.
 *
 * Orden de uso: MLG_GetInfo(), MLG_OpenTagList() (abre la biblioteca grafica),
 * las llamadas que se quieran, MLG_Close().
 *
 * Las llamadas son bloqueantes: MLG_EditPrefsTagList() vuelve cuando el usuario
 * cierra la ventana. No hay retrollamadas.
 *
 * Desde la API 1.5 hay ademas la ventana principal:
 * MLG_MainRunTagList() la abre y espera a que el usuario pulse una accion
 * (Conectar, Emparejar...), MLG_MainStatusTagList() cambia el texto de estado
 * mientras el programa trabaja y MLG_MainClose() la cierra. El programa hace el
 * trabajo; el plugin solo dibuja y dice que boton se pulso.
 *
 * Las funciones estan en sfd/mlgui.sfd y descritas en docs/INTERFACES.md.
 * API de plugins 1.0 (docs/API_PLUGINS.md).
 */
#ifndef MOONLIGHT_GUI_PLUGIN_H
#define MOONLIGHT_GUI_PLUGIN_H

#include <moonlight/types.h>
#include <moonlight/prefs.h>

struct MLGui; /* un sabor abierto; su contenido es cosa del plugin */

/* Con que boton cerro el usuario el editor: lo que devuelve MLG_EditPrefsTagList(). */
#define MLGR_Cancel 0 /* Cancelar: el programa descarta la copia de trabajo */
#define MLGR_Use 1    /* Usar: el programa escribe en ENV: */
#define MLGR_Save 2   /* Guardar: el programa escribe en ENV: y en ENVARC: */

/* Clase de aviso (MLGA_MessageKind). */
#define MLGM_Info 0
#define MLGM_Error 1
#define MLGM_Ask 2 /* desde 1.21: pregunta con Si y No (No por omision); MLG_MessageTagList() devuelve 1 = Si, 0 = No */

/* ---- La ventana principal (desde 1.5) ---------------------------------------------- */

/* Acciones que devuelve MLG_MainRunTagList(): el boton que se pulso. */
#define MLGX_Exit 0     /* Salir o cerrar la ventana */
#define MLGX_Connect 1  /* Conectar: lanzar la sesion */
#define MLGX_Pair 2     /* Emparejar */
#define MLGX_Refresh 3  /* Actualizar: listar las aplicaciones del servidor */
#define MLGX_CloseApp 4 /* Cerrar la aplicacion en marcha en el PC */
#define MLGX_Prefs 5    /* Preferencias */
#define MLGX_Find 6     /* Buscar: buscar servidores en la red y comprobar su estado (desde 1.15) */
#define MLGX_Select 7   /* se eligio otro servidor en el selector: el programa comprueba su estado (desde 1.15) */
#define MLGX_AppSel 8   /* se eligio otra aplicacion: el programa carga su miniatura (desde 1.16; con 1.17 ya no se devuelve) */
#define MLGX_Stop 10    /* Desconectar con la sesion en marcha: lo devuelve MLG_MainStatusTagList() una vez (desde 1.18) */
#define MLGX_StopExit 13  /* Salir del menu con la sesion en marcha: como MLGX_Stop y el programa termina despues (desde 1.19) */
#define MLGX_QuickUse 11  /* Usar en la zona de preferencias rapidas (desde 1.19) */
#define MLGX_QuickSave 12 /* Grabar en la zona de preferencias rapidas (desde 1.19) */
#define MLGX_Deps 16    /* Buscar dependencias del menu Proyecto: el programa hace la comprobacion y la manda con MLGA_Deps (desde 1.28) */
#define MLGX_Cancel 15  /* se pulso Cancelar (o se cerro) en la ventana de MLGA_Notice: lo devuelve MLG_MainStatusTagList() (desde 1.27) */
#define MLGX_Pending 17 /* MLG_MainStatusTagList(): llego un clic durante la pasada; se guardo y lo atiende MLG_MainRunTagList() al volver (0.3.26) */
#define MLGX_Signal 14  /* salto una senal de MLGA_ExtraSigMask: el programa la atiende y vuelve a llamar (desde 1.25) */
#define MLGX_ScreenChanged 18 /* MLG_MainStatusTagList() en modo sesion, una vez: la ventana principal se (re)abrio y puede estar en otra pantalla; el programa lo comprueba con MLGA_ScreenName (desde 1.34, 0.4.8) */
#define MLGX_Art 9      /* Renovar caratulas: el programa vuelve a descargar las miniaturas del servidor (desde 1.16) */

/* Estado de las claves del emparejamiento (MLGuiMain.Paired). */
#define MLGP_Unknown 0
#define MLGP_Yes 1
#define MLGP_No 2

/* Estado de un servidor de la lista (MLGuiMain.ServerState, desde 1.15). */
#define MLGS_Unknown 0 /* aun no se ha comprobado */
#define MLGS_Online 1  /* contesta a /serverinfo */
#define MLGS_Offline 2 /* no contesta */

#define MLG_MAX_SERVERS 16 /* servidores que caben en la lista */
#define MLG_MAX_APPS 32    /* aplicaciones que caben en la lista */
#define MLG_QUICK_FIELDS 8 /* selectores que caben en la zona de preferencias rapidas (hueco reservado; los que hay, en QuickUsed, desde 1.21) */
#define MLG_QUICK_NAME 12  /* bytes por nombre de selector (desde 1.21) */
#define MLGQ_Res 0         /* resolucion */
#define MLGQ_Depth 1       /* profundidad */
#define MLGQ_Fps 2         /* fotogramas por segundo */
#define MLGQ_Pad 3         /* plugin de mandos */
#define MLGQ_Audio 4       /* plugin de audio */
#define MLGQ_Mode 5        /* pantalla completa (0) o ventana (1): video.windowed (desde 1.21) */
                           /* (los MLGQ_* son solo los indices que usa el programa; el plugin dibuja los QuickUsed primeros) */
#define MLG_QUICK_MAX 12   /* etiquetas por selector */
#define MLG_QUICK_LABEL 32 /* bytes por etiqueta */
#define MLG_THUMB_PATH_SIZE 300 /* ruta de la caratula en MLGuiMain.ThumbPath (desde 1.16) */

/* Un servidor de la lista. Name y Address son texto Latin-1 terminado en 0. Port 0 = 47989. */
struct MLGuiServer
{
	UBYTE Name[32];
	UBYTE Address[64];
	ULONG Port;
};

/*
 * Lo que comparten el programa y la ventana principal. Empieza por Size: quien
 * la rellena pone el tamano que conoce; el plugin no toca lo que no cabe en el.
 * Desde la API 1.15 crece por el final con el estado de cada servidor (ServerState, ServerPaired, ServerGame): un
 * plugin de la 1.5 a la 1.14 no los lee, y uno de la 1.15 con un programa antiguo (Size menor) no los toca.
 * "Entrada y salida" = el programa lo rellena antes de MLG_MainRunTagList() y el plugin lo deja con lo que
 * el usuario eligio o escribio.
 */
struct MLGuiMain
{
	ULONG Size;
	ULONG ServerCount;                     /* entrada y salida */
	ULONG ServerSel;                       /* entrada y salida: el servidor en uso */
	struct MLGuiServer Servers[MLG_MAX_SERVERS]; /* entrada y salida */
	ULONG AppCount;                        /* entrada y salida (0 = aun no se han listado) */
	ULONG AppSel;                          /* entrada y salida: la aplicacion elegida */
	UBYTE Apps[MLG_MAX_APPS][64];          /* entrada: titulos */
	ULONG Paired;                          /* entrada: MLGP_* (las claves de este equipo; no dice que el servidor las acepte) */
	/* Desde 1.15, uno por servidor de la lista (mismo indice que Servers[]); el plugin los mueve al quitar un servidor */
	ULONG ServerState[MLG_MAX_SERVERS];    /* entrada: MLGS_* */
	ULONG ServerPaired[MLG_MAX_SERVERS];   /* entrada: MLGP_* segun el servidor (HTTPS con nuestra identidad) */
	ULONG ServerGame[MLG_MAX_SERVERS];     /* entrada: id de la aplicacion en marcha en el PC, 0 = ninguna */
	/*
	 * Desde 1.16: la caratula de la aplicacion elegida. El programa deja aqui la ruta del PNG
	 * de la cache (texto vacio = no hay); el plugin lo ensena con lo que tenga a mano (MUI: Image.mui "5:<ruta>", que lo carga
	 * con datatypes) y, si no hay, un recuadro con el nombre de la aplicacion. El plugin no toca el disco. Un plugin de la 1.5 a
	 * la 1.15 no lo lee; uno de la 1.16 con un programa antiguo (Size menor) no dibuja la zona.
	 */
	UBYTE ThumbPath[MLG_THUMB_PATH_SIZE];  /* entrada: ruta del PNG, o "" */
	/*
	 * Desde 1.17: lo que necesita la cuadricula de fichas. El programa deja, por aplicacion
	 * (mismo indice que Apps[]), la ruta de su PNG en la cache o, si no lo tiene, la de <artdir>/default.png ("" = ninguna) y el
	 * id con signo de la aplicacion en Sunshine (0 = sin id); el plugin compara el id con ServerGame[ServerSel] para poner
	 * "EN MARCHA" y "Reanudar". Con estos datos el plugin elige la aplicacion sin volver al programa (ya no devuelve MLGX_AppSel).
	 * Un plugin 1.5 a 1.16 no lo lee; uno 1.17 con un programa antiguo (Size menor) dibuja las fichas sin caratula ni marca.
	 */
	UBYTE AppThumb[MLG_MAX_APPS][MLG_THUMB_PATH_SIZE]; /* entrada: ruta del PNG de cada aplicacion, o "" */
	ULONG AppId[MLG_MAX_APPS];             /* entrada: id de cada aplicacion (ULONG con el mismo patron que el id con signo), 0 = sin id */
	/*
	 * Desde 1.19: la zona de preferencias rapidas. Los selectores los define el programa (desde 1.21: hasta MLG_QUICK_FIELDS, los QuickUsed primeros, cada uno con su QuickName); para cada uno el programa deja
	 * las etiquetas (QuickLabel[campo][0..QuickCount-1]) y la elegida (QuickSel); el plugin devuelve en QuickSel lo que el usuario
	 * eligio. El programa traduce las etiquetas a las preferencias normales (video.width/height, video.depth, video.fps, module.pad,
	 * module.audio): la zona no tiene valores propios. QuickOn 0 = la zona no se muestra. Un plugin anterior no lo lee; uno 1.19 con
	 * un programa antiguo (Size menor) no dibuja la zona.
	 */
	ULONG QuickOn;                                          /* entrada: 1 = mostrar la zona */
	ULONG QuickUsed;                                        /* entrada: cuantos selectores hay (los primeros de los arrays) */
	UBYTE QuickName[MLG_QUICK_FIELDS][MLG_QUICK_NAME];      /* entrada: el nombre de cada selector, junto a el ("Res", "Modo"...) */
	ULONG QuickCount[MLG_QUICK_FIELDS];                     /* entrada: cuantas etiquetas tiene cada selector */
	ULONG QuickSel[MLG_QUICK_FIELDS];                       /* entrada y salida: la etiqueta elegida */
	UBYTE QuickLabel[MLG_QUICK_FIELDS][MLG_QUICK_MAX][MLG_QUICK_LABEL]; /* entrada: texto de cada etiqueta */
};



/* ---- Etiquetas -------------------------------------------------------------------- */

#define MLGA_Base (TAG_USER | 0x4D470000UL) /* 'MG' */

/* Para MLG_OpenTagList(), MLG_EditPrefsTagList() y MLG_MessageTagList(). */
#define MLGA_PubScreen (MLGA_Base + 1)   /* STRPTR: pantalla publica donde abrir [la de omision] */
#define MLGA_Title (MLGA_Base + 2)       /* STRPTR: titulo de la ventana ["Moonlight"] */
#define MLGA_MessageKind (MLGA_Base + 3) /* MLGM_*, solo MLG_MessageTagList() [MLGM_Info] */
/*
 * ULONG: identificador (MLPID_*) de la preferencia que el programa rechazo
 * en el intento anterior, para que el editor la senale al reabrirse [0: ninguna].
 */
#define MLGA_BadPref (MLGA_Base + 4)
/* Desde 1.5: para MLG_MainRunTagList(). */
#define MLGA_Status (MLGA_Base + 5) /* STRPTR: texto inicial de la linea de estado [vacio] */
/*
 * Desde 1.15, para MLG_MainRunTagList(): ULONG, una accion MLGX_* (distinta de MLGX_Exit) que el plugin devuelve en cuanto
 * la ventana esta abierta, sin esperar al usuario. El programa la usa para buscar servidores con la ventana ya a la vista
 * (asi el estado se ve mientras trabaja). Un plugin anterior la ignora [0: ninguna].
 */
#define MLGA_StartAction (MLGA_Base + 7)
/* Desde 1.5: para MLG_MainStatusTagList(). */
#define MLGA_Busy (MLGA_Base + 6) /* ULONG: TRUE = controles deshabilitados mientras el programa trabaja; FALSE = habilitados [sin cambio] */
/*
 * Desde 1.18, para MLG_MainStatusTagList(): la ventana abierta durante la sesion de video.
 * MLGA_Session TRUE: modo sesion (los controles se deshabilitan y se habilita Desconectar); FALSE: se sale de el [sin cambio].
 * En modo sesion la llamada atiende a MUI hasta que no queda nada y devuelve MLGX_Stop si se pulso Desconectar (si no, ML_OK).
 * MLGA_SigMaskPtr: ULONG *, recibe las senales de la ventana; el programa las espera con Wait() y vuelve a llamar al saltar.
 * Un plugin anterior ignora las dos etiquetas: el programa comprueba ApiMinor >= 18.
 */
#define MLGA_Session (MLGA_Base + 8)
#define MLGA_SigMaskPtr (MLGA_Base + 9)
/*
 * Desde 1.25, para MLG_MainRunTagList(): ULONG, senales que el plugin espera ademas de las de su ventana. Si salta alguna, la llamada
 * vuelve con MLGX_Signal (sin tocar nada de lo elegido en la ventana) y el programa, tras atenderla, vuelve a llamar. Es lo que
 * usa el puerto ARexx (docs/AREXX.md). Un plugin anterior la ignora: el programa comprueba ApiMinor >= 25 [0: ninguna].
 */
#define MLGA_ExtraSigMask (MLGA_Base + 10)
/*
 * Desde 1.26, para MLG_MainStatusTagList(): STRPTR, aviso en una ventana propia que no bloquea (como el "Acerca de"). Un texto abre la
 * ventana (o cambia su texto si ya esta abierta); "" la cierra [sin cambio]. Lo usa el emparejamiento para dejar el PIN a la vista mientras
 * el programa espera a que se escriba en Sunshine. El texto puede llevar saltos de linea. Un plugin anterior ignora la etiqueta: el programa
 * comprueba ApiMinor >= 26 y, si no, el PIN solo sale en la linea de estado.
 */
#define MLGA_Notice (MLGA_Base + 11)
/*
 * Desde 1.27, para MLG_MainStatusTagList(): STRPTR, una segunda linea que cambia (el contador del emparejamiento: "37 s de 120 s") en la ventana de
 * MLGA_Notice, que ahora lleva tambien un boton Cancelar. Se pasa junto con MLGA_Notice al abrirla y despues sola cada segundo. Si se pulsa
 * Cancelar (o se cierra la ventana) la llamada devuelve MLGX_Cancel. Un plugin 1.26 no tiene ni linea ni boton: el programa comprueba ApiMinor >= 27.
 */
#define MLGA_NoticeLine (MLGA_Base + 12)
/*
 * Desde 1.28, para MLG_MainStatusTagList(): struct MLGuiDeps *, el informe de "Buscar dependencias". El plugin abre una ventana propia que no
 * bloquea (como la del PIN y la de Acerca de) y la rellena con el informe: arriba lo que falla (State != MLGD_Ok), debajo lo que hay agrupado
 * por Group, con barra de desplazamiento y un boton Cerrar. COPIA lo que necesite: el programa puede liberar el informe al volver. Si ya hay una
 * abierta, la sustituye. Un plugin anterior la ignora: el programa comprueba ApiMinor >= 28 (y entonces ni siquiera ofrece la accion MLGX_Deps).
 * Los textos fijos de la ventana (titulo, "Falta o falla", "No falta nada", Cerrar) los pone el plugin con su catalogo; los demas vienen ya
 * en el idioma del usuario.
 */
#define MLG_DEP_MAX 48
#define MLG_DEP_GROUPS 8
#define MLG_DEP_TITLE 24
#define MLG_DEP_NAME 40
#define MLG_DEP_VALUE 32
#define MLG_DEP_NOTE 96
#define MLGD_Ok 0   /* esta */
#define MLGD_Fail 1 /* falta, no abre o es demasiado vieja */
struct MLGuiDep
{
	UBYTE Group;                  /* indice en MLGuiDeps.GroupTitle */
	UBYTE State;                  /* MLGD_* */
	UBYTE Name[MLG_DEP_NAME];     /* "videocodec.library" */
	UBYTE Value[MLG_DEP_VALUE];   /* la version ("0.5") o "falta" */
	UBYTE Note[MLG_DEP_NOTE];     /* una linea corta, o vacia */
};
struct MLGuiDeps
{
	ULONG Size;                   /* sizeof(struct MLGuiDeps) */
	ULONG Count;                  /* elementos de Item[] */
	ULONG Groups;                 /* titulos usados en GroupTitle[] */
	UBYTE GroupTitle[MLG_DEP_GROUPS][MLG_DEP_TITLE];
	struct MLGuiDep Item[MLG_DEP_MAX];
};
#define MLGA_Deps (MLGA_Base + 13)
/*
 * Desde 1.29, para MLG_MainStatusTagList(), junto con MLGA_Notice: STRPTR, el texto del boton de la ventana de aviso. Con ella la ventana es un
 * AVISO INFORMATIVO: lleva solo ese boton (sin contador), el boton y cerrar la ventana la cierran por si solos, y
 * MLG_MainStatusTagList() NO devuelve MLGX_Cancel por ella. Sin esta etiqueta la ventana es la del PIN de siempre (con Cancelar y contador).
 * Un plugin anterior a la 1.29 la ignora: el programa comprueba ApiMinor >= 29 antes de mandar un aviso informativo.
 */
#define MLGA_Refresh (MLGA_Base + 15) /* struct MLGuiMain *: pone la ventana principal al dia con estos datos sin salir de MLG_MainStatusTagList (el programa lo usa al empezar la sesion para marcar la aplicacion en marcha; 0.3.27). Un plugin antiguo lo ignora. */
#define MLGA_NoticeButton (MLGA_Base + 14)
/*
 * Desde 1.33 (0.4.7), para MLG_MainStatusTagList(): UBYTE *, un buffer de MLG_SCREENNAME bytes donde el plugin escribe el nombre de la
 * pantalla publica en la que esta ahora la ventana principal, o "" si la ventana no esta abierta o su pantalla no esta en la lista de
 * pantallas publicas. El programa lo pide cuando va a abrir otra ventana (el editor de preferencias, el video en ventana) para que salga
 * en la misma pantalla que la principal, y la pasa como MLGA_PubScreen / MLVA_PubScreen. Un plugin anterior ignora la etiqueta: el
 * programa comprueba ApiMinor >= 33 y pone "" en el buffer antes de la llamada. Si es la unica etiqueta (sin texto ni otras), la llamada
 * solo escribe el nombre y vuelve con ML_OK, sin atender a la ventana (para no tragarse un clic pendiente).
 */
#define MLGA_ScreenName (MLGA_Base + 16)
#define MLG_SCREENNAME 140 /* MAXPUBSCREENNAME (139, intuition/screens.h) + 1 */
#define MLGA_ErrorPtr MLPA_ErrorPtr /* LONG *: recibe el MLERR_* si MLG_OpenTagList() falla (etiqueta comun) */

#endif /* MOONLIGHT_GUI_PLUGIN_H */
