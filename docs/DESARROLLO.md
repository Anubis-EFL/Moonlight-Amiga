# Moonlight-Amiga: guía para quien trabaja en el código

El README (el que lee quien instala el programa)
está en [README.md](../README.md); este es el mapa del árbol de fuentes y cómo
compilarlo. Antes estaba en el README.

## Por dónde empezar a leer

1. [docs/ESPECIFICACION.md](ESPECIFICACION.md) — qué va a hacer y con qué límites.
2. [docs/ARQUITECTURA.md](ARQUITECTURA.md) — en qué piezas se reparte.

El resto: [API de plugins](API_PLUGINS.md), [INTERFACES](INTERFACES.md), [PREFERENCIAS](PREFERENCIAS.md), [DEPENDENCIAS](DEPENDENCIAS.md), [COMPILACION](COMPILACION.md), [VERSIONADO](VERSIONADO.md), [CHANGELOG](../CHANGELOG.md).

## Contenido

```
Moonlight-Amiga/
  README.md  README-en.md  CHANGELOG.md  VERSION
  Makefile.mk
  docs/               especificaciones (la API de plugins, en API_PLUGINS.md)
  src/                el programa: preferencias, cargador de plugins, editor de preferencias
  src/net/            cliente HTTP, serverinfo (H2) y TLS con certificado de cliente (I3a)
  src/pair/           certificado de cliente, firmas, SHA y AES-ECB (I1)
  src/stream/         sesión de streaming (J4), compartida por Moonlight, cola de fotogramas y temporizador (J3)
  src/plat/           capa de plataforma del nucleo (tiempo, hilos, mutex, atomicas); core/amiga/ lleva sus cabeceras
  tools/              gencore.sh (prepara el núcleo para vbcc), mkstrings.py (genera los textos) y MakeCatalogs (catálogos)
  plugins/            los plugins: common/ (esqueleto), mui/, videocodec/, audio/ (ahi y paula) e intuition/ (entrada)
  include/moonlight/  cabeceras públicas: versión, tipos, preferencias, plugins
  sfd/                tablas de funciones de los plugins
  release-files/      textos fijos de la release: guías (.guide) y leeme en es, en, de, fr, it, fichas de Aminet e instaladores
```

## Compilar

Con vbcc desde MSYS2, en la carpeta de la versión:

```
make -f Makefile.mk log        compila, se ve en pantalla y queda en build.log
make -f Makefile.mk release    compila y prepara release/ para pasar al Amiga
```

Todo el detalle está en [docs/COMPILACION.md](COMPILACION.md).
