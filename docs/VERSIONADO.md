# Versionado

Versión del documento: 0.1.2 (16.11.2026)

---

## 1. Numeración

`MAYOR.MENOR.PARCHE`. La primera es la 0.1; después 0.1.1, 0.1.2, 0.1.3…

- **Cada cambio es una versión nueva**, aunque sea una corrección de una
  línea o solo de documentación. No se retoca una versión ya entregada.
- El **parche** sube de uno en uno con cada cambio.
- El **menor** sube cuando se cierra una etapa de la
  y lo decide el usuario. La serie anterior
  queda congelada.
- El **mayor** pasa a 1 cuando el programa hace un flujo completo y estable.

## 2. Una carpeta por versión

```
Moonlight-Amiga/
  doc/        material de terceros: no se toca
  0.1/        esta versión, completa
  0.1.1/      la siguiente, completa
  ...
```

- La carpeta de una versión es el **árbol completo de fuentes y
  documentación**, no solo lo que cambió.
- Una versión nueva se crea copiando la anterior **sin binarios**: nada de
  ejecutables, bibliotecas, `.o`, `build/`, `release/` ni registros de
  compilación. Así no se prueba por error un binario viejo.
- Una carpeta entregada no se modifica. Lo que genera la compilación dentro
  de ella (`build/`, `release/`, `build.log`) no cuenta: se puede borrar y
  rehacer con `make -f Makefile.mk clean` y `release`.

## 3. Qué hay que tocar en cada versión

Los tres deben decir lo mismo:

1. `VERSION` — una línea con el número.
2. `include/moonlight/version.h` — `ML_VERSION_MAJOR`, `ML_VERSION_MINOR`,
   `ML_VERSION_PATCH`, `ML_VERSION_STRING` y `ML_VERSION_DATE`. **Los cinco**:
   de la 0.1.198 a la 0.1.304 `ML_VERSION_PATCH` se quedó en 197 y los registros
   decían «Moonlight 0.1.197» (corregido en la 0.1.305).
3. `CHANGELOG.md` — una entrada nueva arriba del todo.

Además, cuando proceda:

4. El documento de `docs/` que describa lo que cambió, con su línea de
   "Versión del documento" al día.

## 4. Formato del changelog

```
## 0.1.1 (dd.mm.aaaa)

Una frase que diga qué trae la versión.

### Añadido
### Cambiado
### Corregido
### Pendiente de probar
```

Solo las secciones que tengan contenido. "Pendiente de probar" lista lo que
se ha escrito y nadie ha ejecutado todavía en el Amiga; una entrada sale de
ahí cuando el usuario confirma la prueba.

## 5. Versión de las bibliotecas y plugins

AmigaOS solo tiene dos números por biblioteca:

| Proyecto | `lib_Version` | `lib_Revision` |
|---|---|---|
| 0.1 | 1 | 0 |
| 0.1.2 | 1 | 2 |
| 0.2.0 | 2 | 0 |
| 1.0.0 | 100 | 0 |

`lib_Version = MAYOR x 100 + MENOR`, `lib_Revision = PARCHE`. Las macros
`ML_LIB_VERSION` y `ML_LIB_REVISION` lo calculan. Todos los binarios de una
versión llevan el mismo número.

La cadena `$VER:` de cada binario se forma con `ML_VERSTAG("nombre")`.

## 6. Versión de las interfaces

Va aparte de la del proyecto:

- `ML_API_MAJOR` y `ML_API_MINOR` (en `moonlight/types.h`) son la versión de
  la API entre el programa y sus plugins. **No tienen nada que ver con la
  versión del proyecto**: sacar una versión nueva no toca la API. `MINOR`
  sube solo cuando la API *añade* algo; `MAJOR` solo si algo se rompiese, y
  no se prevé. Las reglas y el historial están en
  [API_PLUGINS.md](API_PLUGINS.md).
- El formato del fichero de preferencias no lleva número: es compatible
  hacia delante y hacia atrás por construcción (ver PREFERENCIAS.md).

## 7. Git

Las carpetas por versión son el historial que manda. Quien quiera además un
repositorio puede crearlo en `Moonlight-Amiga/` y etiquetar cada versión
(`v0.1`, `v0.1.1`); el `.gitignore` de cada versión ya excluye los binarios.
