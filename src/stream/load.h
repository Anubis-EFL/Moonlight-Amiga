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
 * load.h - CPU libre del sistema durante la sesion (paso L1, medida M1; 0.1.81).
 *
 * Un proceso del programa a la prioridad mas baja cuenta vueltas de un bucle. La sesion lo calibra 1 s con la
 * maquina en reposo y despues, cada segundo, compara: el cociente es la CPU libre. Es una medida RELATIVA (la cache y
 * el JIT de Emu68 hacen que no sea un porcentaje absoluto): sirve para comparar configuraciones entre si.
 *
 * ML_LoadPercent no usa AmigaOS y se prueba en el PC (tests/host/stream/test_load.c). Lo demas habla con exec y dos.
 */
#ifndef MOONLIGHT_LOAD_H
#define MOONLIGHT_LOAD_H

/* Crea el proceso de carga y lo deja contando. 0 si bien, -1 si no se pudo. */
int ML_LoadStart(void);

/* Vueltas dadas desde ML_LoadStart (da la vuelta a 2^32: se restan dos lecturas con aritmetica sin signo). */
unsigned long ML_LoadCount(void);

/* Para el proceso y espera a que salga (hasta unos 2 s). Se puede llamar sin haber arrancado o dos veces. */
void ML_LoadStop(void);

/*
 * CPU libre en %, de 0 a 100: las vueltas por ms ahora (@dCount en @dMs) frente a las de la calibracion (@baseCount en
 * @baseMs). Devuelve -1 si algun tiempo es 0 o la calibracion es demasiado lenta para dividir (menos de una vuelta por ms).
 */
static inline long ML_LoadPercent(unsigned long dCount, unsigned long dMs, unsigned long baseCount, unsigned long baseMs)
{
	unsigned long base, rate;

	if (dMs == 0 || baseMs == 0)
		return -1;
	base = baseCount / baseMs;
	if (base == 0)
		return -1;
	rate = dCount / dMs;
	if (rate >= base)
		return 100;
	return (long)((rate * 100UL) / base);
}

#endif /* MOONLIGHT_LOAD_H */
