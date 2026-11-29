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
 * stdatomic.h - las atomicas de C11 que usa moonlight-common-c, para vbcc y
 * AmigaOS 3.x.
 *
 * Hay un solo procesador y las tareas se reparten el tiempo (exec): ningun
 * otro procesador toca estas variables, y las interrupciones tampoco.
 *  - load y store: un acceso alineado de 1 o 4 bytes es una sola
 *    instruccion, no se parte; basta que sea volatile.
 *  - fetch_add, fetch_sub, exchange y compare_exchange: entre Forbid() y
 *    Permit() (en plat_atomic.c), que impide el cambio de tarea.
 * memory_order se acepta y se ignora.
 *
 * Solo hay tipos de 1 byte (bool) y de 4 (int, uint), que son los unicos que
 * usa el nucleo. MLPlat (prueba "sizes") comprueba que long mide 4 bytes.
 */
#ifndef ML_STDATOMIC_H
#define ML_STDATOMIC_H

/* Sin cabeceras de exec: el nucleo no debe ver tipos del Amiga. long = 32 bits en vbcc 68k. */
typedef volatile unsigned char  atomic_bool;
typedef volatile long           atomic_int;
typedef volatile unsigned long  atomic_uint;

typedef enum {
    memory_order_relaxed = 0,
    memory_order_consume,
    memory_order_acquire,
    memory_order_release,
    memory_order_acq_rel,
    memory_order_seq_cst
} memory_order;

/* plat_atomic.c: todas devuelven el valor anterior (Cas, 1 si cambio) */
long ML_AtomicAdd32(volatile long *p, long v);
long ML_AtomicXchg32(volatile long *p, long v);
long ML_AtomicXchg8(volatile unsigned char *p, long v);
long ML_AtomicCas32(volatile long *p, long *expected, long desired);

#define atomic_load_explicit(p, o)        (*(p))
#define atomic_store_explicit(p, v, o)    (*(p) = (v))
#define atomic_load(p)                    (*(p))
#define atomic_store(p, v)                (*(p) = (v))

#define atomic_fetch_add_explicit(p, v, o) ML_AtomicAdd32((volatile long *)(p), (long)(v))
#define atomic_fetch_sub_explicit(p, v, o) ML_AtomicAdd32((volatile long *)(p), -(long)(v))
#define atomic_exchange_explicit(p, v, o) \
    (sizeof(*(p)) == 1 ? ML_AtomicXchg8((volatile unsigned char *)(p), (long)(v)) \
                       : ML_AtomicXchg32((volatile long *)(p), (long)(v)))
#define atomic_compare_exchange_strong_explicit(p, e, d, s, f) \
    ML_AtomicCas32((volatile long *)(p), (long *)(e), (long)(d))

#define atomic_fetch_add(p, v)  atomic_fetch_add_explicit((p), (v), memory_order_seq_cst)
#define atomic_fetch_sub(p, v)  atomic_fetch_sub_explicit((p), (v), memory_order_seq_cst)
#define atomic_exchange(p, v)   atomic_exchange_explicit((p), (v), memory_order_seq_cst)

#endif /* ML_STDATOMIC_H */
