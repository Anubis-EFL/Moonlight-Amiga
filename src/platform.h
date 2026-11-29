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
 * platform.h - lo unico que cambia entre el Amiga y la prueba en el PC.
 *
 * El codigo del programa pide memoria con ML_ALLOC() y la devuelve con
 * ML_FREE(). En el Amiga son AllocVec() y FreeVec() de exec.library, como
 * manda la filosofia del sistema. Al compilar la prueba en un PC
 * (-DML_HOST_TEST, ver tests/host/) son calloc() y free(), y asi la logica
 * de las preferencias se puede probar sin Amiga.
 *
 * Nada mas se esconde aqui: cada pieza que necesite otra cosa distinta en el
 * PC debe quedarse en un fichero que la prueba del PC no compila.
 */
#ifndef MOONLIGHT_PLATFORM_H
#define MOONLIGHT_PLATFORM_H

#ifdef ML_HOST_TEST

#include <stdlib.h>
#define ML_ALLOC(size) calloc(1, (size))
#define ML_FREE(ptr) free(ptr)

#else

#include <exec/memory.h>
#include <proto/exec.h>
#define ML_ALLOC(size) AllocVec((size), MEMF_PUBLIC | MEMF_CLEAR)
#define ML_FREE(ptr) FreeVec(ptr)

#endif /* ML_HOST_TEST */

#endif /* MOONLIGHT_PLATFORM_H */
