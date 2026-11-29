#!/bin/sh
# Moonlight-Amiga
# Copyright (C) 2026 Anubis (Enrique Ferrari Lorenzo)
# Este programa es software libre: puedes redistribuirlo y/o modificarlo
# segun los terminos de la Licencia Publica General de GNU, version 3
# (GNU GPL v3), publicada por la Free Software Foundation.
# Se distribuye SIN NINGUNA GARANTIA, ni siquiera la de COMERCIALIZACION o
# IDONEIDAD PARA UN FIN CONCRETO. Ver el fichero COPYING.
# gencore.sh - prepara una copia del nucleo (moonlight-common-c) lista para vbcc.
#
# Uso: gencore.sh <carpeta de moonlight-common-c> <carpeta de salida> <core/amiga>
#
# Por que una copia: vbcc ignora "#pragma once" (las cabeceras se leerian
# varias veces y darian funciones redefinidas) y no esta claro en que orden
# busca las cabeceras con comillas. Asi que:
#   - los .c se copian tal cual;
#   - cada .h se copia envuelto en #ifndef/#define/#endif y sin "#pragma once";
#   - encima se copian las cabeceras sustitutas de core/amiga (Platform.h,
#     PlatformThreads.h, PlatformSockets.h, stdatomic.h, enet/unix.h);
#   - nanors va APLANADO en <salida>/nanors (rs.c, rs.h, oblas_lite.c y las
#     cabeceras de deps/obl) con nanors_patch.h anadido a oblas_common.h;
#     oblas_common.c no se copia: lo sustituye src/plat/plat_nanors.c.
# El original (moonlight-common-c, la carpeta que se da como primer argumento) no se modifica nunca.
set -e
CORE="$1"; OUT="$2"; AMIGA="$3"
[ -d "$CORE/src" ] || { echo "gencore: no existe $CORE/src" >&2; exit 1; }
[ -d "$CORE/nanors" ] || { echo "gencore: no existe $CORE/nanors" >&2; exit 1; }

wrap() {  # wrap <entrada> <salida> [fichero a anadir al final]
    n=$(basename "$2" | tr 'a-z.-' 'A-Z__')
    { echo "#ifndef ML_G_$n"
      echo "#define ML_G_$n"
      grep -v '^#pragma once' "$1" || true
      if [ -n "$3" ]; then cat "$3"; fi
      echo
      echo "#endif"
    } > "$2"
}

rm -rf "$OUT"
mkdir -p "$OUT/nanors"
for f in "$CORE"/src/*.c; do cp "$f" "$OUT/"; done
for f in "$CORE"/src/*.h; do wrap "$f" "$OUT/$(basename "$f")"; done

cp "$CORE/nanors/rs.c" "$OUT/nanors/"
wrap "$CORE/nanors/rs.h" "$OUT/nanors/rs.h"
cp "$CORE/nanors/deps/obl/oblas_lite.c" "$OUT/nanors/"
for f in "$CORE"/nanors/deps/obl/*.h; do
    b=$(basename "$f")
    if [ "$b" = "oblas_common.h" ]; then
        wrap "$f" "$OUT/nanors/$b" "$AMIGA/nanors_patch.h"
    else
        wrap "$f" "$OUT/nanors/$b"
    fi
done

cp -R "$AMIGA"/. "$OUT"/
echo "gencore: listo en $OUT"
