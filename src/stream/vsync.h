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
 * vsync.h - la tarea que apunta los pulsos de refresco (paso F4, 0.1.92).
 *
 * Es del programa, no de un plugin (regla 12: los plugins no crean tareas). Una tarea con su propia graphics.library llama a WaitTOF()
 * en bucle y apunta la hora de cada retorno en una tabla fija; no escribe en la consola ni pide memoria. Solo mide: con CADENCE apagada
 * no se arranca. SIN compilar con vbcc ni probar en el Amiga.
 */
#ifndef MOONLIGHT_VSYNC_H
#define MOONLIGHT_VSYNC_H

#define ML_VSYNC_MAX 8192 /* pulsos que se apuntan (unos 138 s a 59 Hz); pasado eso la tarea sigue pero deja de apuntar */

/*
 * Crea la tarea. Dos usos, que pueden ir juntos (0.1.94):
 *   - @clock != NULL (CADENCE): apunta la hora en us de cada pulso en la tabla (la misma hora que usa quien anota las presentaciones);
 *   - @task != NULL (PACING): en cada pulso avisa con Signal(@task, @sigMask). La senal es de la tarea que la creo (AllocSignal); si la tarea
 *     tarda en atenderla, la siguiente se junta con ella y se cuenta (ML_VsyncCoalesced).
 * 0 si bien, -1 si no se pudo.
 */
int ML_VsyncStart(unsigned long (*clock)(void), void *task, unsigned long sigMask);

/* Pulsos que ha dado la tarea en total (aunque la tabla ya este llena) y los que llegaron cuando el aviso anterior seguia sin atender. */
unsigned long ML_VsyncTotal(void);
unsigned long ML_VsyncCoalesced(void);

/* Pulsos apuntados en la tabla hasta ahora (solo con @clock) (se puede leer con la tarea en marcha). */
unsigned long ML_VsyncCount(void);

/* La tabla de horas (ML_VsyncCount() entradas validas). Leerla despues de ML_VsyncStop(). */
const unsigned long *ML_VsyncTimes(void);

/* Para la tarea y espera a que salga (hasta unos 2 s). Se puede llamar sin haber arrancado o dos veces. */
void ML_VsyncStop(void);

#endif /* MOONLIGHT_VSYNC_H */
