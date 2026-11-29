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
 * gui_prefs.h - el programa pide al plugin de interfaz que edite las
 * preferencias (ACTION PREFS). src/gui_prefs.c
 */
#ifndef MOONLIGHT_GUI_PREFS_H
#define MOONLIGHT_GUI_PREFS_H

#include <moonlight/types.h>
#include "mlprefs.h"

/*
 * Abre el plugin de interfaz (el pedido en @gui_name, o el de mayor
 * prioridad), deja editar una copia de @prefs y, si el usuario acepta y las
 * reglas se cumplen, copia el resultado a @prefs.
 *
 * *@action recibe MLGR_Cancel, MLGR_Use o MLGR_Save: el programa decide que
 * escribir (ENV: para Usar, ENV: y ENVARC: para Guardar).
 *
 * Devuelve ML_OK o un MLERR_*: MLERR_NODEVICE si no hay plugin de interfaz.
 */
LONG GUIP_EditPrefs(struct MLPrefs *prefs, CONST_STRPTR gui_name, LONG *action);

/*
 * 0.1.248: el motivo que dio MLP_Check() (@reason, en español, para las pruebas del PC) en el idioma del usuario, segun la
 * preferencia culpable @bad_id. Si no se conoce, devuelve @reason tal cual. prefs.c se queda sin AmigaOS.
 */
CONST_STRPTR GUIP_ReasonText(ULONG bad_id, CONST_STRPTR reason);

#endif
