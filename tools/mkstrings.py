#!/usr/bin/env python3
# mkstrings.py - genera src/stream/mlstrings.h a partir de catalogs/Moonlight.cd (0.1.243).
#
# Mismo planteamiento que tools/mkstrings.py de ArexxIde (el .cd es el ESPAÑOL INTEGRADO; CatComp es un ejecutable de AmigaOS y
# no corre en el PC). Produce:
#   - #define MSG_xxx n          siempre
#   - la tabla de cadenas integradas, solo si se define MLSTRINGS_TABLE antes de incluirlo (lo hace src/stream/mlloc.c)
#   - comprueba que no haya ids ni nombres repetidos, que cada formato (%d, %lu, %s) este bien escrito y, si se
#     pasa un .ct, que la traduccion tenga los MISMOS formatos y en el MISMO orden que el original.
#
# Uso: python3 tools/mkstrings.py catalogs/Moonlight.cd src/stream/mlstrings.h [catalogs/english.ct ...]
# El .cd y el .ct son ISO-8859-1. Las cadenas salen con escapes octales para no depender de la codificacion del fuente.
import re
import sys


def unescape(s, where):
    out = []
    i = 0
    while i < len(s):
        ch = s[i]
        if ch == '\\':
            i += 1
            if i >= len(s):
                raise SystemExit('%s: barra al final de la cadena' % where)
            nxt = s[i]
            if nxt == 'n':
                out.append('\n')
            elif nxt == 't':
                out.append('\t')
            elif nxt == '\\':
                out.append('\\')
            else:
                raise SystemExit('%s: escape \\%s no admitido' % (where, nxt))
        else:
            out.append(ch)
        i += 1
    return ''.join(out)


def parse_cd(path):
    entries = []
    pending = None
    with open(path, encoding='latin-1') as f:
        for n, raw in enumerate(f, 1):
            line = raw.rstrip('\r\n')
            if not line or line.startswith(';') or line.startswith('##'):
                continue
            m = re.match(r'^(MSG_\w+)\s*\((\d+)//?\)\s*$', line)
            if m:
                pending = (m.group(1), int(m.group(2)))
                continue
            if pending:
                entries.append((pending[0], pending[1], unescape(line, '%s:%d' % (path, n))))
                pending = None
    return entries


def parse_ct(path):
    out = {}
    pending = None
    with open(path, encoding='latin-1') as f:
        for n, raw in enumerate(f, 1):
            line = raw.rstrip('\r\n')
            if not line or line.startswith(';') or line.startswith('##'):
                continue
            m = re.match(r'^(MSG_\w+)\s*$', line)
            if m:
                pending = m.group(1)
                continue
            if pending:
                out[pending] = unescape(line, '%s:%d' % (path, n))
                pending = None
    return out


FMT = re.compile(r'%(?:%|[-+ #0]*\d*(?:\.\d+)?(?:l|h)?[dsuxXc])')


def formats(s, where):
    res = []
    i = 0
    while i < len(s):
        if s[i] == '%':
            m = FMT.match(s, i)
            if not m:
                raise SystemExit('%s: formato no valido cerca de "%s"' % (where, s[i:i + 6]))
            if m.group(0) != '%%':
                res.append(m.group(0))
            i = m.end()
        else:
            i += 1
    return res


def c_escape(s):
    out = []
    for ch in s:
        o = ord(ch)
        if ch == '\\':
            out.append('\\\\')
        elif ch == '"':
            out.append('\\"')
        elif 32 <= o < 127:
            out.append(ch)
        else:
            out.append('\\%03o' % (o & 0xFF))
    return ''.join(out)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    entries = parse_cd(src)
    names, ids = set(), set()
    for name, num, text in entries:
        if name in names or num in ids:
            raise SystemExit('%s: nombre o id repetido: %s (%d)' % (src, name, num))
        names.add(name)
        ids.add(num)
        formats(text, '%s %s' % (src, name))
    orig = dict((n, t) for n, _, t in entries)
    for ct in sys.argv[3:]:
        tr = parse_ct(ct)
        for name, text in tr.items():
            if name not in orig:
                raise SystemExit('%s: %s no existe en el .cd' % (ct, name))
            a = [re.sub(r'^%[-+ #0]*\d*(?:\.\d+)?', '%', x) for x in formats(orig[name], name)]
            b = [re.sub(r'^%[-+ #0]*\d*(?:\.\d+)?', '%', x) for x in formats(text, '%s %s' % (ct, name))]
            if a != b:
                raise SystemExit('%s: %s: formatos distintos del original (%s frente a %s)' % (ct, name, b, a))
        falta = [n for n in orig if n not in tr]
        print('%s: %d de %d cadenas traducidas%s' % (ct, len(tr), len(orig), (' (faltan: %s)' % ', '.join(falta)) if falta else ''))
    with open(dst, 'w', encoding='ascii', newline='\n') as f:
        f.write('/* mlstrings.h - GENERADO por tools/mkstrings.py desde %s.\n' % src)
        f.write(' * No editar a mano: cambiar el .cd y volver a generar.\n */\n')
        f.write('#ifndef MOONLIGHT_MLSTRINGS_H\n#define MOONLIGHT_MLSTRINGS_H\n\n')
        for name, num, _ in entries:
            f.write('#define %s %d\n' % (name, num))
        f.write('\n#endif /* MOONLIGHT_MLSTRINGS_H */\n\n')
        f.write('#ifdef MLSTRINGS_TABLE\n')
        f.write('/* Tabla de cadenas integradas (espanol). */\n')
        f.write('struct MLStrEntry { LONG id; const char *str; };\n')
        f.write('static const struct MLStrEntry MLStrTable[] = {\n')
        for name, num, text in entries:
            f.write('\t{ %d, "%s" },  /* %s */\n' % (num, c_escape(text), name))
        f.write('};\n')
        f.write('#define MLSTR_COUNT (sizeof(MLStrTable) / sizeof(MLStrTable[0]))\n')
        f.write('#endif\n')
    print('mlstrings.h: %d cadenas -> %s' % (len(entries), dst))


if __name__ == '__main__':
    main()
