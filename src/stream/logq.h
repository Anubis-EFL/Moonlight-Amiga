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
 * logq.h - registro en disco sin bloquear al que escribe (0.1.148).
 *
 * Hasta la 0.1.147 cada linea del registro se escribia en la SD en el mismo hilo que la generaba (Open, Seek, Write y
 * Close): los hilos del nucleo, entre ellos el que recibe el video, se paraban unas decenas de ms por linea. Ahora quien
 * escribe solo copia la linea a una cola en memoria y un proceso aparte la pasa al fichero. SIN compilar con vbcc ni probar en el Amiga.
 */
#ifndef MOONLIGHT_LOGQ_H
#define MOONLIGHT_LOGQ_H

/* Arranca el proceso que escribe en @path (el fichero ya existe, lo creo quien llama). 0 si bien, -1 si no se pudo:
 * entonces ML_LogqPut sigue escribiendo directamente, como antes. */
int ML_LogqStart(const char *path);

/* Una linea (sin salto final). No espera al disco. Si no hay proceso, la escribe en el momento. Se puede llamar desde
 * cualquier tarea. Si la cola esta llena, la linea se pierde y se cuenta. */
void ML_LogqPut(const char *path, const char *line);

/* 0.1.152: escribe la linea en @path YA (Open, Seek al final, Write, Close), sin pasar por la cola y sin esperar al proceso del registro.
 * Para trazas que deben estar en disco aunque el programa se rompa justo despues (diagnostico de gurus). Lenta (decenas de ms en la SD). */
void ML_LogqWriteNow(const char *path, const char *line);

/* Escribe lo que quede en la cola y para el proceso (espera hasta unos 5 s). Se puede llamar sin haber arrancado. */
void ML_LogqStop(void);

/* Lineas perdidas por cola llena desde ML_LogqStart. */
unsigned long ML_LogqDropped(void);

#endif
