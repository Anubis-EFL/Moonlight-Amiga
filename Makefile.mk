# Makefile.mk - Moonlight-Amiga
#
# Compilador: vbcc (objetivo +aos68k) desde un interprete de MSYS2.
# Uso, desde la carpeta de la version:
#
#   make -f Makefile.mk             compila todo (lo mismo que "all")
#   make -f Makefile.mk log         compila todo; la salida se ve en pantalla
#                                   y ademas queda escrita en build.log
#   make -f Makefile.mk public     compila todo y prepara public/: solo lo necesario para usar el programa (release publica)
#   make -f Makefile.mk release     compila todo y prepara la carpeta release/
#                                   con lo que hay que pasar al Amiga
#   make -f Makefile.mk log release     lo mismo que release, con registro
#   make -f Makefile.mk check       solo comprueba las cabeceras publicas
#   make -f Makefile.mk hosttest    prueba en el PC la logica de las preferencias
#                                   (usa el gcc del PC, no vbcc; no toca el Amiga)
#   make -f Makefile.mk clean       borra build/, release/ y build.log
#
# Las ordenes se muestran completas mientras se ejecutan (modo detallado) y
# vc se llama con -v para que ensene tambien las suyas.
#
# Los SDK y las fuentes de terceros NO van en el proyecto. Por omision buscan en la carpeta ext/ (EXT), con
# esta forma (cada uno lo consigue por su cuenta; "make -f Makefile.mk deps" dice que falta):
#
#   ext/NDK3.2/Include_H                          NDK 3.2
#   ext/MUI/Developer/C/Include                   SDK de MUI 3.8
#   ext/MCC_Guigfx/Developer/C/Include            SDK de Guigfx.mcc
#   ext/emu68-vchiq-library-0.5/videocodec/include   videocodec.library
#   ext/Picasso96Develop/Include                  SDK de Picasso96
#   ext/AHI/Developer/include/C                   SDK de AHI 4
#   ext/Roadshow-SDK-1.8/netinclude               Roadshow (netinclude)
#   ext/AmiSSL/Developer/include                  SDK de AmiSSL 6.1
#   ext/moonlight-common-c                        moonlight-common-c con sus submodulos (enet, nanors)
#
# Si estan en otro sitio, se dan en la linea de ordenes:
#
#   make -f Makefile.mk NDK_INC=/d/ruta/al/NDK3.2/Include_H
#
# o, de forma permanente en una maquina, en Makefile.mk.local (opcional, no se versiona ni se publica), p. ej.:
#
#   EXT = /d/ruta/a/mis/sdk
#   NDK_INC = /c/otra/ruta/NDK3.2/Include_H
#   VBCC_DIR = /c/vbcc      (solo si vbcc no esta ya configurado en el entorno)
#
# Si la configuracion +aos68k de vbcc ya conoce las cabeceras del NDK, se deja NDK_INC vacio.
#
# SIN PROBAR: este fichero todavia no se ha ejecutado en la maquina de
# compilacion. Ver CHANGELOG.md, "Pendiente de probar".

# ---- Version: sale del fichero VERSION, no se escribe aqui ------------------

VERSION := $(strip $(shell cat VERSION))

# ---- Compilador --------------------------------------------------------------

CC       = vc
TARGET   = +aos68k
CPU      = 68020
# Optimizacion: OPT_HOT es la del codigo que corre en cada fotograma (el nucleo de moonlight-common-c, la correccion de errores
# nanors, ENet, la sesion y mlstream); el resto va con -O1. Para probar mas velocidad:  make OPT_HOT="-O2 -speed"  (tras "make clean",
# porque make no mira esta variable). 0.1.224.
OPT_HOT  = -O1
# EXT: carpeta con los SDK y las fuentes de terceros (ver arriba).
EXT      ?= ext
# Donde esta vbcc, SOLO si el entorno no lo tiene ya (variable VBCC y PATH).
# Vacio = no se toca nada. No se llama VBCC a proposito: una VBCC vacia aqui
# taparia la del entorno y vc diria "No config file!".
VBCC_DIR =
NDK_INC  = $(EXT)/NDK3.2/Include_H
# MUI_INC: cabeceras de MUI (el SDK de MUI 3.8: ...\MUI\Developer\C\Include).
MUI_INC  = $(EXT)/MUI/Developer/C/Include
# GG_INC: cabeceras de Guigfx.mcc (paquete MCC_Guigfx: ...\Developer\C\Include; se incluye como <MUI/Guigfx_mcc.h>).
GG_INC   = $(EXT)/MCC_Guigfx/Developer/C/Include
# VC_INC: cabecera de videocodec.library (libraries/videocodec.h).
VC_INC   = $(EXT)/emu68-vchiq-library-0.5/videocodec/include
# P96_INC: cabeceras de Picasso96 (libraries/Picasso96.h).
P96_INC  = $(EXT)/Picasso96Develop/Include
# AHI_INC: cabeceras de AHI (devices/ahi.h), del SDK de AHI 4.
AHI_INC  = $(EXT)/AHI/Developer/include/C

# Ajustes propios de esta maquina (opcional): sobrescribe lo de arriba.
-include Makefile.mk.local

ifneq ($(strip $(VBCC_DIR)),)
export VBCC := $(VBCC_DIR)
export PATH := $(VBCC_DIR)/bin:$(PATH)
endif

INCLUDES = -Iinclude $(if $(strip $(NDK_INC)),-I$(NDK_INC),)
PLUG_INCLUDES = $(INCLUDES) -Iplugins/common $(if $(strip $(MUI_INC)),-I$(MUI_INC),)
VC_INCLUDES = $(PLUG_INCLUDES) -I$(VC_INC) -I$(P96_INC)
AU_INCLUDES = $(PLUG_INCLUDES) -I$(AHI_INC) -Iplugins/audio
CFLAGS   = $(TARGET) -c99 -cpu=$(CPU) -v $(INCLUDES)

# ---- Carpetas ------------------------------------------------------------------

BUILD    = build
RELEASE  = release
# Dentro de release/ va un cajon listo para copiar tal cual al Amiga.
DRAWER   = $(RELEASE)/Moonlight
PUBLIC   = public
PUBDRAWER = $(PUBLIC)/Moonlight
# Guias y leeme, uno por idioma (espanol, ingles, aleman, frances, italiano): van tal cual a la raiz del cajon.
DOCFILES = release-files/Moonlight.guide release-files/Moonlight_en.guide release-files/Moonlight_de.guide release-files/Moonlight_fr.guide release-files/Moonlight_it.guide \
           release-files/LEEME.txt release-files/README.txt release-files/LIESMICH.txt release-files/LISEZMOI.txt release-files/LEGGIMI.txt COPYING
LOGFILE  = build.log

# ---- Que se entrega ------------------------------------------------------------
#
# Cada version que anada un binario lo apunta en la lista que le toca; la
# regla "release" lo coloca en su sitio sin mas cambios.
#
#   PROGRAMS  ejecutables                    -> Moonlight/
#   PLUGINS   plugins (todos .mlplug)        -> Moonlight/Plugins/
#   LIBS      bibliotecas propias o de
#             terceros que se redistribuyen  -> Moonlight/libs/
#   CATALOGS  catalogos de locale            -> Moonlight/catalogs/
#   TEXTS     textos para el usuario         -> Moonlight/
#
# Esta version entrega el programa Moonlight, las pruebas MLPlay (video),
# MLAPlay (audio) y MLInput (entrada), MLVBL (WaitTOF) y los plugins mui, videocodec, ahi,
# paula e intuition.

PROGRAMS = $(BUILD)/Moonlight
# Programas de prueba: solo en el arbol interno. El repositorio publico no lleva tools/ (salvo gencore.sh, mkstrings.py y
# MakeCatalogs) ni tests/, y alli "make" y "make public" compilan solo lo que se entrega.
TESTPROGS = $(BUILD)/MLPlay $(BUILD)/MLAPlay $(BUILD)/MLATest $(BUILD)/MLInput $(BUILD)/MLPad $(BUILD)/MLPlat $(BUILD)/MLSock $(BUILD)/MLEnet $(BUILD)/MLCore $(BUILD)/MLCrypto $(BUILD)/MLHttp $(BUILD)/MLMcast $(BUILD)/MLCert $(BUILD)/MLPair $(BUILD)/MLApps $(BUILD)/MLLaunch $(BUILD)/MLStream $(BUILD)/MLVBL $(BUILD)/MLRexxTest
ifneq ($(wildcard tools/mlplay/mlplay.c),)
PROGRAMS += $(TESTPROGS)
endif
PLUGINS  = $(BUILD)/mui.mlplug $(BUILD)/reaction.mlplug $(BUILD)/videocodec.mlplug $(BUILD)/videocodecwin.mlplug $(BUILD)/ahi.mlplug $(BUILD)/paula.mlplug $(BUILD)/intuition.mlplug $(BUILD)/lowlevel.mlplug $(BUILD)/gip.mlplug
LIBS     =
CATALOGS =
TEXTS    = CHANGELOG.md

# ---- Fuentes del programa -------------------------------------------------------
#
# Las preferencias estan dentro del programa (no son una biblioteca): ver
# docs/PREFERENCIAS.md. prefs_file.c es lo unico que habla con AmigaOS; las
# demas piezas de las preferencias son codigo puro y las prueba "hosttest".

PREFS_PURE = src/prefs_table.c src/prefs.c src/prefs_codec.c
# servers_text.c es codigo puro (lo prueba hosttest); servers.c lee y escribe el fichero; gui_main.c es la ventana principal (M2, 0.1.70).
MOONLIGHT_SRC = src/main.c $(PREFS_PURE) src/prefs_file.c src/plugin.c src/gui_prefs.c src/gui_main.c src/gui_deps.c src/rexx.c src/servers.c src/servers_text.c
MOONLIGHT_OBJ = $(patsubst src/%.c,$(BUILD)/%.o,$(MOONLIGHT_SRC))
HEADERS = $(wildcard include/moonlight/*.h) $(wildcard src/*.h)

# Lo que compila "all": la comprobacion de cabeceras y todos los binarios.
ALL_TARGETS = $(PROGRAMS) $(PLUGINS) $(LIBS)
ifneq ($(wildcard tests/check_headers.c),)
ALL_TARGETS += $(BUILD)/check_headers.o
endif

# Lo que compila "log" si no se le da otro objetivo.
T = all

# 0.1.243: textos en el idioma del usuario. src/stream/mlstrings.h se genera de catalogs/Moonlight.cd (el espanol integrado) y comprueba las
# traducciones (.ct); si se cambia el .cd hay que volver a generarlo:   make -f Makefile.mk strings
strings:
	python3 tools/mkstrings.py catalogs/Moonlight.cd src/stream/mlstrings.h catalogs/english.ct

.PHONY: strings all check deps hosttest hostll hostgip hostinput hostplat hostnet hostpair hosttls hoststream release public clean

# ---- Compilar con registro ----------------------------------------------------------
#
# "log" se puede escribir sola o junto a lo que se quiere hacer:
#
#   make -f Makefile.mk log             compila todo
#   make -f Makefile.mk log release     compila todo y prepara release/
#   make -f Makefile.mk log hosttest    (cualquier otro objetivo)
#
# tee ensena la salida en pantalla mientras la escribe en build.log. Con
# "pipefail" un error de compilacion no queda tapado por tee. Cuando "log"
# esta entre los objetivos, esta llamada solo lanza otra identica (sin "log")
# dentro del registro; los demas objetivos no hacen nada aqui para no
# ejecutarse dos veces.

ifneq ($(filter log,$(MAKECMDGOALS)),)
LOG_OUTER = 1
T = $(or $(strip $(filter-out log,$(MAKECMDGOALS))),all)
endif

.PHONY: log
log:
	@echo "== Moonlight $(VERSION): compilando '$(T)', registro en $(LOGFILE) =="
	@bash -o pipefail -c '$(MAKE) -f Makefile.mk $(T) 2>&1 | tee $(LOGFILE)' \
		|| { echo "== HA FALLADO: mirar $(LOGFILE) =="; exit 1; }
	@echo "== Registro completo en $(LOGFILE) =="

ifdef LOG_OUTER
# Los demas objetivos ya los ha hecho la llamada interior.
$(filter-out log,$(MAKECMDGOALS)): ; @:
else

# ---- Compilar --------------------------------------------------------------------

all: $(ALL_TARGETS)
	@echo "== Moonlight $(VERSION): compilacion terminada =="

# deps: comprueba que estan los SDK y las fuentes de terceros donde las rutas de arriba dicen (no compila nada).
# Sale con error si falta algo imprescindible; las rutas se cambian en la linea de ordenes o en Makefile.mk.local.
.PHONY: deps
deps:
	@echo "Moonlight-Amiga: dependencias para compilar (EXT=$(EXT))"
	@miss=0; \
	chk() { if [ -f "$$2/$$3" ]; then echo "  bien   $$1 = $$2"; else echo "  FALTA  $$1 = $$2   (no esta $$3)"; miss=1; fi; }; \
	if [ -n "$(strip $(NDK_INC))" ]; then chk NDK_INC "$(NDK_INC)" exec/types.h; else echo "  (NDK_INC vacio: se usa el de la configuracion de vbcc)"; fi; \
	chk MUI_INC "$(MUI_INC)" libraries/mui.h; \
	chk GG_INC "$(GG_INC)" MUI/Guigfx_mcc.h; \
	chk VC_INC "$(VC_INC)" libraries/videocodec.h; \
	chk P96_INC "$(P96_INC)" libraries/Picasso96.h; \
	chk AHI_INC "$(AHI_INC)" devices/ahi.h; \
	chk RS_INC "$(RS_INC)" sys/socket.h; \
	chk AMISSL_INC "$(AMISSL_INC)" libraries/amisslmaster.h; \
	chk CORE_DIR "$(CORE_DIR)" src/Limelight.h; \
	chk ENET_DIR "$(ENET_DIR)" include/enet/enet.h; \
	chk CORE_DIR/nanors "$(CORE_DIR)" nanors/rs.h; \
	if command -v $(CC) >/dev/null 2>&1; then echo "  bien   compilador $(CC)"; else echo "  FALTA  compilador $(CC) (vbcc con +aos68k)"; miss=1; fi; \
	if [ $$miss -ne 0 ]; then echo "Falta algo: ver docs/en/BUILDING.md, section 2."; exit 1; fi; echo "Todo esta."

check: $(BUILD)/check_headers.o
	@echo "== Cabeceras correctas =="

$(BUILD)/check_headers.o: tests/check_headers.c $(wildcard include/moonlight/*.h)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c tests/check_headers.c -o $(BUILD)/check_headers.o

# El programa: cada fichero de src/ a objeto, y luego se enlaza. Nada se
# enlaza estaticamente salvo el arranque y la biblioteca de C de vbcc.
$(BUILD)/%.o: src/%.c $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -O1 -c $< -o $@

# $(BUILD)/Moonlight se enlaza mas abajo, junto a MLStream: lleva el mismo nucleo y modulos (ACTION STREAM, 0.1.62).

# ---- Plugins -----------------------------------------------------------------------
#
# Todo plugin se compone de las tres piezas comunes de plugins/common/ y de
# sus propios ficheros (docs/API_PLUGINS.md, apartado 2). El orden de
# enlace importa: plugstart.o el primero, plugend.o el ultimo. Sin
# biblioteca de C ni arranque: -nostdlib.

PLUG_COMMON_FIRST = $(BUILD)/plugins/plugstart.o
PLUG_COMMON_MID   = $(BUILD)/plugins/plugcore.o
PLUG_COMMON_LAST  = $(BUILD)/plugins/plugend.o

MUI_SRC = plugins/mui/mui_plugin.c plugins/mui/mui_editor.c plugins/mui/mui_main.c plugins/mui/mui_glue.c
MUI_OBJ = $(patsubst plugins/mui/%.c,$(BUILD)/plugins/mui_%.o,$(MUI_SRC))

# 0.1.251: los plugins de interfaz traducen sus textos con su propia copia de mlloc.c (el catalogo es el mismo, Moonlight.catalog);
# cada .mlplug tiene sus globales (LocaleBase) y abre el catalogo al abrir el sabor (MLLoc_Open en GUI_OpenTagList).
PLUG_LOC_OBJ = $(BUILD)/plugins/plugloc.o

$(PLUG_LOC_OBJ): src/stream/mlloc.c src/stream/mlloc.h src/stream/mlstrings.h
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -Isrc/stream -O1 -c $< -o $@

$(BUILD)/plugins/plugstart.o: plugins/common/plugstart.s
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c $< -o $@

$(BUILD)/plugins/plugend.o: plugins/common/plugend.s
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c $< -o $@

$(BUILD)/plugins/plugcore.o: plugins/common/plugcore.c $(HEADERS)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -O1 -c $< -o $@

$(BUILD)/plugins/mui_%.o: plugins/mui/%.c $(HEADERS) $(wildcard plugins/mui/*.h) src/stream/mlloc.h src/stream/mlstrings.h
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -I$(GG_INC) -Iplugins/mui -Isrc/stream -O1 -c $< -o $@

$(BUILD)/mui.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(MUI_OBJ) $(PLUG_LOC_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(MUI_OBJ) $(PLUG_LOC_OBJ) $(PLUG_COMMON_LAST)

RA_SRC = plugins/reaction/ra_plugin.c plugins/reaction/ra_main.c plugins/reaction/ra_editor.c plugins/reaction/ra_glue.c
RA_OBJ = $(patsubst plugins/reaction/%.c,$(BUILD)/plugins/ra_%.o,$(RA_SRC))

$(BUILD)/plugins/ra_%.o: plugins/reaction/%.c $(HEADERS) $(wildcard plugins/reaction/*.h) src/stream/mlloc.h src/stream/mlstrings.h
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -Iplugins/reaction -Isrc/stream -O1 -c $< -o $@

$(BUILD)/reaction.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(RA_OBJ) $(PLUG_LOC_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(RA_OBJ) $(PLUG_LOC_OBJ) $(PLUG_COMMON_LAST)

VC_SRC = plugins/videocodec/vc_plugin.c plugins/videocodec/vc_screen.c plugins/videocodec/vc_stream.c plugins/videocodec/vc_sps.c plugins/videocodec/vc_status.c
VC_OBJ = $(patsubst plugins/videocodec/%.c,$(BUILD)/plugins/vc_%.o,$(VC_SRC))

$(BUILD)/plugins/vc_%.o: plugins/videocodec/%.c $(HEADERS) $(wildcard plugins/videocodec/*.h)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(VC_INCLUDES) -Iplugins/videocodec -O1 -c $< -o $@

$(BUILD)/videocodec.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(VC_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(VC_OBJ) $(PLUG_COMMON_LAST)

# ---- videocodecwin.mlplug (0.1.178): lo mismo que videocodec.mlplug pero en una ventana del Workbench ----
# Un solo fichero propio; comparte vc_calls.h y vc_sps.c con videocodec.mlplug.
$(BUILD)/plugins/vcw_plugin.o: plugins/videocodecwin/vcw_plugin.c $(HEADERS) $(wildcard plugins/videocodec/*.h)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(VC_INCLUDES) -Iplugins/videocodec -Isrc/stream -O1 -c $< -o $@

$(BUILD)/videocodecwin.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(BUILD)/plugins/vcw_plugin.o $(BUILD)/plugins/vc_vc_sps.o $(BUILD)/plugins/vc_vc_status.o $(PLUG_LOC_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(BUILD)/plugins/vcw_plugin.o $(BUILD)/plugins/vc_vc_sps.o $(BUILD)/plugins/vc_vc_status.o $(PLUG_LOC_OBJ) $(PLUG_COMMON_LAST)

# ---- Plugins de audio: ahi.mlplug y paula.mlplug ----------------------------------------
# Los dos comparten au_plugin.c (ficha, decodificar Opus, tabla de funciones)
# y cada uno aporta su salida: au_ahi.c o au_paula.c.

AU_COMMON_OBJ = $(BUILD)/plugins/aud_au_plugin.o

$(BUILD)/plugins/aud_%.o: plugins/audio/%.c $(HEADERS) $(wildcard plugins/audio/*.h)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(AU_INCLUDES) -O1 -c $< -o $@

$(BUILD)/ahi.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(AU_COMMON_OBJ) $(BUILD)/plugins/aud_au_ahi.o $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(AU_COMMON_OBJ) $(BUILD)/plugins/aud_au_ahi.o $(PLUG_COMMON_LAST)

$(BUILD)/paula.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(AU_COMMON_OBJ) $(BUILD)/plugins/aud_au_paula.o $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(AU_COMMON_OBJ) $(BUILD)/plugins/aud_au_paula.o $(PLUG_COMMON_LAST)

# ---- Plugin de entrada: intuition.mlplug -------------------------------------------------
# Teclado y raton de una ventana de Intuition.

IN_SRC = plugins/intuition/in_plugin.c plugins/intuition/in_keymap.c
IN_OBJ = $(patsubst plugins/intuition/%.c,$(BUILD)/plugins/in_%.o,$(IN_SRC))

$(BUILD)/plugins/in_%.o: plugins/intuition/%.c $(HEADERS) $(wildcard plugins/intuition/*.h)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -Iplugins/intuition -O1 -c $< -o $@

$(BUILD)/intuition.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(IN_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(IN_OBJ) $(PLUG_COMMON_LAST)

# ---- Plugin de mandos: lowlevel.mlplug (0.1.98, K3b) ------------------------------------------

LL_SRC = plugins/lowlevel/ll_plugin.c
LL_OBJ = $(patsubst plugins/lowlevel/%.c,$(BUILD)/plugins/ll_%.o,$(LL_SRC))

$(BUILD)/plugins/ll_%.o: plugins/lowlevel/%.c $(HEADERS) $(wildcard plugins/lowlevel/*.h)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -Iplugins/lowlevel -O1 -c $< -o $@

$(BUILD)/lowlevel.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(LL_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(LL_OBJ) $(PLUG_COMMON_LAST)

# ---- Plugin de mandos: gip.mlplug (0.1.100, K3c) -------------------------------------------

GIP_SRC = plugins/gip/gip_plugin.c
GIP_OBJ = $(patsubst plugins/gip/%.c,$(BUILD)/plugins/gip_%.o,$(GIP_SRC))

$(BUILD)/plugins/gip_%.o: plugins/gip/%.c $(HEADERS) $(wildcard plugins/gip/*.h)
	mkdir -p $(BUILD)/plugins
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -Iplugins/gip -O1 -c $< -o $@

$(BUILD)/gip.mlplug: $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(GIP_OBJ) $(PLUG_COMMON_LAST)
	$(CC) $(TARGET) -cpu=$(CPU) -nostdlib -v -o $@ $(PLUG_COMMON_FIRST) $(PLUG_COMMON_MID) $(GIP_OBJ) $(PLUG_COMMON_LAST)

# ---- MLInput: prueba de entrada sin red ---------------------------------------------------
# Enlaza el cargador de plugins del programa (src/plugin.c) tal cual.

$(BUILD)/mlinput.o: tools/mlinput/mlinput.c $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -O1 -c $< -o $@

$(BUILD)/MLInput: $(BUILD)/mlinput.o $(BUILD)/plugin.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlinput.o $(BUILD)/plugin.o

# ---- MLRexxTest: ventana de MUI para probar el puerto ARexx (0.1.278; solo en la release interna) ---------

$(BUILD)/mlrexxtest.o: tools/mlrexxtest/mlrexxtest.c plugins/mui/mui_calls.h $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(PLUG_INCLUDES) -Iplugins/mui -O1 -c $< -o $@

$(BUILD)/MLRexxTest: $(BUILD)/mlrexxtest.o $(BUILD)/plugins/mui_mui_glue.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlrexxtest.o $(BUILD)/plugins/mui_mui_glue.o

# ---- MLPad: prueba de mandos sin red (0.1.97, K3a) --------------------------------------------

$(BUILD)/mlpad.o: tools/mlpad/mlpad.c $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -O1 -c $< -o $@

$(BUILD)/MLPad: $(BUILD)/mlpad.o $(BUILD)/plugin.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlpad.o $(BUILD)/plugin.o

# ---- MLAPlay: prueba de audio sin red ---------------------------------------------------

$(BUILD)/mlaplay.o: tools/mlaplay/mlaplay.c $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -O1 -c $< -o $@

$(BUILD)/MLAPlay: $(BUILD)/mlaplay.o $(BUILD)/plugin.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlaplay.o $(BUILD)/plugin.o

# ---- MLATest: AHI y audio.device directamente, sin plugins ----------------------------

$(BUILD)/mlatest.o: tools/mlatest/mlatest.c $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(AHI_INC) -O1 -c $< -o $@

$(BUILD)/MLATest: $(BUILD)/mlatest.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlatest.o

# ---- MLPlay: prueba de video sin red ---------------------------------------------------
# Enlaza el cargador de plugins del programa (src/plugin.c) tal cual.

$(BUILD)/mlplay.o: tools/mlplay/mlplay.c $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -O1 -c $< -o $@

$(BUILD)/MLPlay: $(BUILD)/mlplay.o $(BUILD)/plugin.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlplay.o $(BUILD)/plugin.o

# ---- MLVBL: mide WaitTOF() y ScrollVPort() (F3; 0.1.91) -----------
# Usa las llamadas escritas a mano de plugins/videocodec/vc_calls.h (no el plugin) y el proceso de CPU libre de src/stream/load.c.
# VC_INCLUDES lleva las cabeceras de Picasso96 y videocodec que vc_calls.h necesita.

$(BUILD)/mlvbl.o: tools/mlvbl/mlvbl.c plugins/videocodec/vc_calls.h src/stream/load.h $(HEADERS)
	mkdir -p $(BUILD)
	$(CC) $(TARGET) -c99 -cpu=$(CPU) -v $(VC_INCLUDES) -Iplugins/videocodec -O1 -c $< -o $@

$(BUILD)/MLVBL: $(BUILD)/mlvbl.o $(BUILD)/stream_load.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlvbl.o $(BUILD)/stream_load.o

# ---- MLBase: prueba de bsdsocket.library con varios procesos (0.1.306, ampliada en la 0.1.307 a 0.1.312) -----------------
# APARTE: no esta en PROGRAMS ni en "all", asi que no entra en release/. Se compila sola, sin la capa de plataforma ni el
# nucleo: solo mlbase.c con las cabeceras del NDK y las de Roadshow (RS_INC). "make MLBase" o "make build/MLBase".

$(BUILD)/mlbase.o: tools/mlbase/mlbase.c include/moonlight/version.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(RS_INC) -O1 -c $< -o $@

$(BUILD)/MLBase: $(BUILD)/mlbase.o
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlbase.o

.PHONY: MLBase
MLBase: $(BUILD)/MLBase

# ---- Prueba en el PC ------------------------------------------------------------------
#
# Compila con el gcc del PC (HOSTCC) la logica de las preferencias y la
# prueba de tests/host/, y la ejecuta. Sirve para no esperar al Amiga: lo que
# toca el sistema (prefs_file.c, main.c) no entra aqui.

HOSTCC = gcc

hosttest:
	mkdir -p $(BUILD)
	$(HOSTCC) -std=c99 -Wall -Wextra -Wno-missing-field-initializers -pedantic -DML_HOST_TEST -Itests/host/shim -Iinclude -Isrc \
		$(PREFS_PURE) tests/host/test_prefs.c -o $(BUILD)/test_prefs
	$(BUILD)/test_prefs
	@echo "== Prueba de preferencias en el PC: terminada =="
	$(HOSTCC) -std=c99 -Wall -Wextra -Wno-missing-field-initializers -pedantic -DML_HOST_TEST -Itests/host/shim -Iinclude -Isrc \
		src/servers_text.c tests/host/test_servers.c -o $(BUILD)/test_servers
	$(BUILD)/test_servers
	@echo "== Prueba de la lista de servidores en el PC: terminada =="
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Isrc/pair tests/host/test_serverkey.c src/pair/mlserverkey.c -o $(BUILD)/test_serverkey
	$(BUILD)/test_serverkey
	@echo "== Prueba de los nombres de certificado por servidor en el PC: terminada =="
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Isrc/art tests/host/test_artpath.c src/art/artpath.c -o $(BUILD)/test_artpath
	$(BUILD)/test_artpath
	@echo "== Prueba de las miniaturas (formato y reduccion) en el PC: terminada =="

# ---- Capa de plataforma (paso G) y MLPlat -----------------------------------------------
# Los .c de src/plat/ son lo que sustituye a Platform.c y PlatformThreads.c de
# moonlight-common-c. core/amiga/ lleva las cabeceras que sustituyen a las del
# nucleo y va DELANTE en -I. MLPlat no usa Limelight.h.

PLAT_SRC = src/plat/plat_atomic.c src/plat/plat_time.c src/plat/plat_thread.c src/plat/plat_main.c src/plat/plat_mem.c
PLAT_OBJ = $(patsubst src/plat/%.c,$(BUILD)/plat_%.o,$(PLAT_SRC))
PLAT_FLAGS = -Icore/amiga -DML_PLAT_NO_LIMELIGHT

$(BUILD)/plat_%.o: src/plat/%.c src/plat/plat_internal.h core/amiga/Platform.h core/amiga/PlatformThreads.h core/amiga/stdatomic.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(PLAT_FLAGS) -O1 -c $< -o $@

$(BUILD)/mlplat.o: tools/mlplat/mlplat.c src/plat/plat_internal.h core/amiga/Platform.h core/amiga/PlatformThreads.h core/amiga/stdatomic.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(PLAT_FLAGS) -O1 -c $< -o $@

$(BUILD)/MLPlat: $(BUILD)/mlplat.o $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlplat.o $(PLAT_OBJ)

# ---- Sockets (paso G, parte 2) y MLSock ---------------------------------------------------
# Cabeceras de Roadshow (netinclude del SDK). Se pueden cambiar con RS_INC=...
RS_INC ?= $(EXT)/Roadshow-SDK-1.8/netinclude
SOCK_FLAGS = $(PLAT_FLAGS) -I$(RS_INC)

$(BUILD)/plat_sock.o: src/plat/plat_sock.c src/plat/plat_internal.h core/amiga/PlatformSockets.h core/amiga/Platform.h core/amiga/PlatformThreads.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -O1 -c $< -o $@

$(BUILD)/mlsock.o: tools/mlsock/mlsock.c src/plat/plat_internal.h core/amiga/PlatformSockets.h core/amiga/PlatformThreads.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -O1 -c $< -o $@

$(BUILD)/MLSock: $(BUILD)/mlsock.o $(BUILD)/plat_sock.o $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlsock.o $(BUILD)/plat_sock.o $(PLAT_OBJ)

# ---- ENet (paso G, parte 2b) y MLEnet -----------------------------------------------------
# ENet (cgutman/enet) se compila SIN tocarlo; lo que en ENet es unix.c lo hace
# src/plat/plat_enet.c y core/amiga/enet/unix.h sustituye a enet/unix.h.
# Las fuentes de ENet vienen con moonlight-common-c (submodulo enet), fuera del arbol del proyecto.
ENET_DIR ?= $(CORE_DIR)/enet
ENET_FILES = callbacks compress host list packet peer protocol
ENET_OBJ_LIB = $(patsubst %,$(BUILD)/enet_%.o,$(ENET_FILES))
ENET_OBJ = $(ENET_OBJ_LIB) $(BUILD)/plat_enet.o
ENET_FLAGS = $(SOCK_FLAGS) -I$(ENET_DIR)/include

$(BUILD)/enet_%.o: $(ENET_DIR)/%.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(ENET_FLAGS) -O1 -c $< -o $@

$(BUILD)/plat_enet.o: src/plat/plat_enet.c src/plat/plat_internal.h core/amiga/enet/unix.h core/amiga/PlatformSockets.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(ENET_FLAGS) -O1 -c $< -o $@

$(BUILD)/mlenet.o: tools/mlenet/mlenet.c src/plat/plat_internal.h core/amiga/enet/unix.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(ENET_FLAGS) -O1 -c $< -o $@

$(BUILD)/MLEnet: $(BUILD)/mlenet.o $(ENET_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlenet.o $(ENET_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)

# ---- Nucleo (moonlight-common-c) con nanors (paso G, parte 3) y MLCore ------------------
# tools/gencore.sh hace una copia del nucleo en build/core (cabeceras con
# guardas, sustitutas de core/amiga encima, nanors aplanado). Los .c de
# upstream que NO se compilan: Platform.c, PlatformSockets.c (los sustituye
# src/plat/) y PlatformCrypto.c (plat_crypto.c + plat_amissl.c sobre AmiSSL desde la 0.1.39;
# plat_crypto_stub.c queda en el arbol pero ya no se enlaza).

CORE_DIR ?= $(EXT)/moonlight-common-c
CORE_GEN = $(BUILD)/core
CORE_SKIP = Platform.c PlatformSockets.c PlatformCrypto.c
CORE_NAMES = $(filter-out $(CORE_SKIP),$(notdir $(wildcard $(CORE_DIR)/src/*.c)))
CORE_OBJ = $(patsubst %.c,$(BUILD)/core_%.o,$(CORE_NAMES))
NANORS_OBJ = $(BUILD)/nanors_rs.o $(BUILD)/nanors_oblas_lite.o $(BUILD)/plat_nanors.o
# El nucleo se compila CON Limelight.h: las capas de src/plat van en una segunda
# version (corep_*) sin ML_PLAT_NO_LIMELIGHT.
CPLAT_SRC = plat_atomic plat_time plat_thread plat_main plat_mem plat_sock plat_enet plat_crypto plat_amissl
CPLAT_OBJ = $(patsubst %,$(BUILD)/corep_%.o,$(CPLAT_SRC))
# Estos dos necesitan las cabeceras de AmiSSL (libraries/amisslmaster.h, amissl/tags.h).
AMISSL_INC ?= $(EXT)/AmiSSL/Developer/include
$(BUILD)/corep_plat_crypto.o $(BUILD)/corep_plat_amissl.o: CORE_FLAGS += -I$(AMISSL_INC)
CORE_FLAGS = -I$(CORE_GEN) -I$(CORE_GEN)/nanors -I$(RS_INC) -I$(ENET_DIR)/include -DHAS_SOCKLEN_T -DNDEBUG

$(CORE_GEN)/.stamp: tools/gencore.sh $(wildcard core/amiga/*.h) $(wildcard core/amiga/enet/*.h) $(wildcard $(CORE_DIR)/src/*) $(wildcard $(CORE_DIR)/nanors/*.[ch]) $(wildcard $(CORE_DIR)/nanors/deps/obl/*)
	mkdir -p $(BUILD)
	sh tools/gencore.sh $(CORE_DIR) $(CORE_GEN) core/amiga
	touch $@

$(BUILD)/core_%.o: $(CORE_GEN)/.stamp
	$(CC) $(CFLAGS) $(CORE_FLAGS) $(OPT_HOT) -c $(CORE_GEN)/$*.c -o $@

$(BUILD)/nanors_%.o: $(CORE_GEN)/.stamp
	$(CC) $(CFLAGS) $(CORE_FLAGS) $(OPT_HOT) -c $(CORE_GEN)/nanors/$*.c -o $@

$(BUILD)/plat_nanors.o: src/plat/plat_nanors.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -O1 -c $< -o $@

$(BUILD)/corep_%.o: src/plat/%.c src/plat/plat_internal.h src/plat/amissl_min.h $(CORE_GEN)/.stamp
	$(CC) $(CFLAGS) $(CORE_FLAGS) $(OPT_HOT) -c $< -o $@

$(BUILD)/mlcore.o: tools/mlcore/mlcore.c $(CORE_GEN)/.stamp
	$(CC) $(CFLAGS) $(CORE_FLAGS) -O1 -c $< -o $@

$(BUILD)/MLCore: $(BUILD)/mlcore.o $(CORE_OBJ) $(NANORS_OBJ) $(CPLAT_OBJ) $(ENET_OBJ_LIB)
# -lmieee: el nucleo usa float/double (InputStream, ControlStream, SdpGenerator).
# vbcc los resuelve con las bibliotecas compartidas mathieeesingbas/doubbas/
# doubtrans.library (estan en LIBS: de AmigaOS 3.x), sin FPU ni codigo estatico.
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlcore.o $(CORE_OBJ) $(NANORS_OBJ) $(CPLAT_OBJ) $(ENET_OBJ_LIB) -lmieee

# ---- Cifrado con AmiSSL (paso H1) y MLCrypto -------------------------------------------
# Cabeceras de AmiSSL: solo se usan libraries/amisslmaster.h y amissl/tags.h.
# proto/amissl.h NO compila con vbcc (0.1.37), por eso src/plat/amissl_min.h.
# PlatformCrypto.h es el del nucleo (build/core), detras de core/amiga en -I.
AMISSL_INC ?= $(EXT)/AmiSSL/Developer/include
SSL_FLAGS = $(PLAT_FLAGS) -I$(CORE_GEN) -I$(AMISSL_INC)
CRYPTO_OBJ = $(BUILD)/ssl_plat_amissl.o $(BUILD)/ssl_plat_crypto.o

$(BUILD)/ssl_%.o: src/plat/%.c src/plat/plat_internal.h src/plat/amissl_min.h $(CORE_GEN)/.stamp
	$(CC) $(CFLAGS) $(SSL_FLAGS) -O1 -c $< -o $@

$(BUILD)/mlcrypto.o: tools/mlcrypto/mlcrypto.c src/plat/plat_internal.h $(CORE_GEN)/.stamp
	$(CC) $(CFLAGS) $(PLAT_FLAGS) -I$(CORE_GEN) -O1 -c $< -o $@

$(BUILD)/MLCrypto: $(BUILD)/mlcrypto.o $(CRYPTO_OBJ) $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlcrypto.o $(CRYPTO_OBJ) $(PLAT_OBJ)

# ---- Cliente HTTP y serverinfo (paso H2) y MLHttp ----------------------------------------
# src/net/ lleva la parte pura (mlhttp_parse, mlxml, serverinfo, mlhttp_xchg; las prueba
# "hostnet" en el PC) y la que usa sockets (mlsockio, mlhttp, serverinfo_get, pairhttp), que se
# compila como MLSock: contra la capa de plataforma sin Limelight (SOCK_FLAGS).
NET_SRC = mlhttp_parse mlxml serverinfo applist appasset launch mlhttp_xchg mlsockio mlhttp serverinfo_get pairhttp
NET_OBJ = $(patsubst %,$(BUILD)/net_%.o,$(NET_SRC))
NET_HDR = $(wildcard src/net/*.h) core/amiga/PlatformSockets.h

$(BUILD)/net_%.o: src/net/%.c $(NET_HDR)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -Isrc/net -O1 -c $< -o $@

$(BUILD)/mlhttp.o: tools/mlhttp/mlhttp.c $(NET_HDR) src/plat/plat_internal.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -O1 -c $< -o $@

$(BUILD)/MLHttp: $(BUILD)/mlhttp.o $(NET_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlhttp.o $(NET_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)

# MLMcast (M3a): prueba del descubrimiento mDNS. Usa src/net/mdns.c (puro).
$(BUILD)/mlmcast.o: tools/mlmcast/mlmcast.c src/net/mdns.h src/plat/plat_internal.h core/amiga/PlatformSockets.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -O1 -c $< -o $@

$(BUILD)/MLMcast: $(BUILD)/mlmcast.o $(BUILD)/net_mdns.o $(BUILD)/plat_sock.o $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlmcast.o $(BUILD)/net_mdns.o $(BUILD)/plat_sock.o $(PLAT_OBJ)

# hostnet: la parte pura de src/net/ en el PC (cabeceras HTTP, chunked, XML, serverinfo y el
# intercambio HTTP sobre un transporte falso).
hostnet:
	mkdir -p $(BUILD)/hostnet
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/net/test_net.c \
		src/net/mlhttp_parse.c src/net/mlxml.c src/net/serverinfo.c src/net/applist.c -o $(BUILD)/hostnet/test_net
	$(BUILD)/hostnet/test_net
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/net/test_xchg.c \
		src/net/mlhttp_parse.c src/net/mlhttp_xchg.c -o $(BUILD)/hostnet/test_xchg
	$(BUILD)/hostnet/test_xchg
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/net/test_applist.c \
		src/net/mlxml.c src/net/applist.c src/net/serverinfo.c -o $(BUILD)/hostnet/test_applist
	$(BUILD)/hostnet/test_applist
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/net/test_launch.c \
		src/net/mlxml.c src/net/launch.c src/net/serverinfo.c -o $(BUILD)/hostnet/test_launch
	$(BUILD)/hostnet/test_launch
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Isrc/net tests/host/net/test_mdns.c \
		src/net/mdns.c -o $(BUILD)/hostnet/test_mdns
	$(BUILD)/hostnet/test_mdns
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Isrc/net tests/host/net/test_appasset.c src/net/appasset.c \
		src/net/serverinfo.c src/net/mlxml.c -o $(BUILD)/hostnet/test_appasset
	$(BUILD)/hostnet/test_appasset

# ---- Certificado de cliente, SHA y AES-ECB (paso I1) y MLCert -------------------------------
# src/pair/: mlhex (puro), mlpki (SHA, AES-ECB) y mlident (clave RSA, certificado, firmas) con
# AmiSSL por amissl_min.h. Se compilan como el cifrado de H1 (SSL_FLAGS).
PAIR_SRC = mlhex mlserverkey mlpki mlident
PAIR_OBJ = $(patsubst %,$(BUILD)/pair_%.o,$(PAIR_SRC))
# mlpair (los pasos del emparejamiento) usa el analizador XML de src/net: solo lo enlaza MLPair.
# (0.1.44 lo metio en PAIR_OBJ y MLCert fallo al enlazar: ML_XmlTag/ML_XmlAttr sin definir.)
PAIRFLOW_OBJ = $(BUILD)/pair_mlpair.o
PAIR_HDR = $(wildcard src/pair/*.h) src/plat/amissl_min.h

$(BUILD)/pair_%.o: src/pair/%.c $(PAIR_HDR) $(CORE_GEN)/.stamp
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SSL_FLAGS) -Isrc/pair -Isrc/plat -O1 -c $< -o $@

$(BUILD)/mlcert.o: tools/mlcert/mlcert.c $(PAIR_HDR) src/plat/plat_internal.h $(CORE_GEN)/.stamp
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(PLAT_FLAGS) -I$(CORE_GEN) -O1 -c $< -o $@

$(BUILD)/MLCert: $(BUILD)/mlcert.o $(PAIR_OBJ) $(CRYPTO_OBJ) $(PLAT_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(BUILD)/mlcert.o $(PAIR_OBJ) $(CRYPTO_OBJ) $(PLAT_OBJ)

# ---- TLS con certificado de cliente (paso I3a): src/net/mltls y compania ----------------------
# mltls.c solo usa AmiSSL (amissl_min.h); mlhttps, serverinfo_tls y pairhttps usan ademas los
# sockets (mlsockio). Por eso se compilan con las dos cosas (TLS_FLAGS) y aparte de NET_OBJ, que
# MLHttp y MLSock enlazan sin AmiSSL.
TLS_SRC = mltls mlhttps serverinfo_tls applist_tls appasset_tls launch_tls pairhttps
TLS_OBJ = $(patsubst %,$(BUILD)/tls_%.o,$(TLS_SRC))
TLS_FLAGS = $(SOCK_FLAGS) -I$(CORE_GEN) -I$(AMISSL_INC) -Isrc/plat -Isrc/net

$(BUILD)/tls_%.o: src/net/%.c $(NET_HDR) $(PAIR_HDR) $(CORE_GEN)/.stamp
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(TLS_FLAGS) -O1 -c $< -o $@

# ---- MLPair: emparejar con Sunshine, pasos 1 a 5 (pasos I2 e I3a) ------------------------
# Une el cliente HTTP y HTTPS (NET_OBJ, TLS_OBJ: sockets y AmiSSL) con el emparejamiento
# (PAIR_OBJ, PAIRFLOW_OBJ: AmiSSL).
MLPAIR_OBJ = $(BUILD)/mlpair.o $(NET_OBJ) $(TLS_OBJ) $(PAIR_OBJ) $(PAIRFLOW_OBJ) $(CRYPTO_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)

$(BUILD)/mlpair.o: tools/mlpair/mlpair.c $(PAIR_HDR) $(NET_HDR) src/plat/plat_internal.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -Isrc/pair -O1 -c $< -o $@

$(BUILD)/MLPair: $(MLPAIR_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(MLPAIR_OBJ)

# ---- MLApps: lista las aplicaciones del servidor por HTTPS (paso I3b) ----------------------
# Mismas piezas que MLPair (identidad, HTTP, HTTPS) mas applist/applist_tls (ya en NET_OBJ y TLS_OBJ).
# No enlaza PAIRFLOW_OBJ: no empareja.
MLAPPS_OBJ = $(BUILD)/mlapps.o $(NET_OBJ) $(TLS_OBJ) $(PAIR_OBJ) $(CRYPTO_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)

$(BUILD)/mlapps.o: tools/mlapps/mlapps.c $(PAIR_HDR) $(NET_HDR) src/plat/plat_internal.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -Isrc/pair -O1 -c $< -o $@

$(BUILD)/MLApps: $(MLAPPS_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(MLAPPS_OBJ)

# ---- MLLaunch: arranca y cancela una aplicacion por HTTPS (paso J1) ------------------------------
# Mismas piezas que MLApps (launch y launch_tls ya estan en NET_OBJ y TLS_OBJ).
MLLAUNCH_OBJ = $(BUILD)/mllaunch.o $(NET_OBJ) $(TLS_OBJ) $(PAIR_OBJ) $(CRYPTO_OBJ) $(BUILD)/plat_sock.o $(PLAT_OBJ)

$(BUILD)/mllaunch.o: tools/mllaunch/mllaunch.c $(PAIR_HDR) $(NET_HDR) src/plat/plat_internal.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOCK_FLAGS) -Isrc/pair -O1 -c $< -o $@

$(BUILD)/MLLaunch: $(MLLAUNCH_OBJ)
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(MLLAUNCH_OBJ)

# ---- MLStream: la conexion con el nucleo; cuenta (J2) y entrega el video al plugin (J3) -----------
# Enlaza el nucleo con la capa "con nucleo" (corep_*) y, SIN plat_*.o ni ssl_plat_*.o (duplicarian simbolos),
# los modulos de red, TLS y emparejamiento (net_*, tls_*, pair_*), que solo usan funciones de la capa y no
# Limelog.
# J3 anade el cargador de plugins (plugin.o), la cola de fotogramas y el temporizador (src/stream/).
STREAM_HDR = src/stream/framequeue.h src/stream/audioqueue.h src/stream/inputmap.h src/stream/padmap.h src/stream/actions.h src/stream/tick.h src/stream/load.h src/stream/logq.h src/stream/vsync.h src/stream/cadence.h src/stream/session.h src/stream/mlloc.h src/stream/mlstrings.h src/plugin.h
# Caratulas: src/art/ (artpath puro; art_file guarda el PNG en la cache con dos.library).
# appasset (puro) va en NET_SRC y appasset_tls en TLS_SRC; mlserverkey, en PAIR_SRC.
ART_OBJ = $(BUILD)/art_artpath.o $(BUILD)/art_art_file.o
$(BUILD)/art_%.o: src/art/%.c src/art/artpath.h src/art/art_file.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc/art -O1 -c $< -o $@
STREAM_OBJ = $(ART_OBJ) $(BUILD)/stream_framequeue.o $(BUILD)/stream_audioqueue.o $(BUILD)/stream_inputmap.o $(BUILD)/stream_padmap.o $(BUILD)/stream_tick.o $(BUILD)/stream_load.o $(BUILD)/stream_logq.o $(BUILD)/stream_vsync.o $(BUILD)/stream_session.o $(BUILD)/stream_actions.o $(BUILD)/stream_mlloc.o
MLSTREAM_OBJ = $(BUILD)/mlstream.o $(CORE_OBJ) $(NANORS_OBJ) $(CPLAT_OBJ) $(ENET_OBJ_LIB) $(NET_OBJ) $(TLS_OBJ) $(PAIR_OBJ) $(PAIRFLOW_OBJ) $(STREAM_OBJ) $(BUILD)/plugin.o

$(BUILD)/mlstream.o: tools/mlstream/mlstream.c $(NET_HDR) $(PAIR_HDR) $(STREAM_HDR) $(HEADERS) src/plat/plat_internal.h $(CORE_GEN)/.stamp
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE_FLAGS) -Isrc/pair $(OPT_HOT) -c $< -o $@

# La sesion (0.1.61) usa el nucleo (Limelight.h) y los modulos de red y emparejamiento: las mismas opciones que mlstream.o.
$(BUILD)/stream_session.o: src/stream/session.c $(NET_HDR) $(PAIR_HDR) $(STREAM_HDR) $(HEADERS) src/plat/plat_internal.h $(CORE_GEN)/.stamp
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE_FLAGS) -Isrc -Isrc/pair $(OPT_HOT) -c $< -o $@

$(BUILD)/stream_actions.o: src/stream/actions.c $(NET_HDR) $(PAIR_HDR) $(STREAM_HDR) $(HEADERS) src/plat/plat_internal.h $(CORE_GEN)/.stamp
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(CORE_FLAGS) -Isrc -Isrc/pair $(OPT_HOT) -c $< -o $@

$(BUILD)/stream_%.o: src/stream/%.c $(STREAM_HDR)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc $(OPT_HOT) -c $< -o $@

# hoststream: la cola de fotogramas (src/stream/framequeue.c) y los histogramas (include/moonlight/hist.h) en el PC.
hoststream:
	mkdir -p $(BUILD)/hoststream
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/stream/test_fq.c src/stream/framequeue.c -o $(BUILD)/hoststream/test_fq
	$(BUILD)/hoststream/test_fq
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/stream/test_aq.c src/stream/audioqueue.c -o $(BUILD)/hoststream/test_aq
	$(BUILD)/hoststream/test_aq
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Itests/host/shim -Iinclude tests/host/stream/test_im.c src/stream/inputmap.c -o $(BUILD)/hoststream/test_im
	$(BUILD)/hoststream/test_im
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Itests/host/shim -Iinclude tests/host/stream/test_padmap.c src/stream/padmap.c -o $(BUILD)/hoststream/test_padmap
	$(BUILD)/hoststream/test_padmap
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Iinclude tests/host/stream/test_hist.c -o $(BUILD)/hoststream/test_hist
	$(BUILD)/hoststream/test_hist
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/stream/test_load.c -o $(BUILD)/hoststream/test_load
	$(BUILD)/hoststream/test_load
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -Iinclude tests/host/stream/test_stat.c -o $(BUILD)/hoststream/test_stat
	$(BUILD)/hoststream/test_stat
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/stream/test_sps.c -o $(BUILD)/hoststream/test_sps
	$(BUILD)/hoststream/test_sps
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/stream/test_cadence.c -o $(BUILD)/hoststream/test_cadence
	$(BUILD)/hoststream/test_cadence
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/stream/test_pacer.c -o $(BUILD)/hoststream/test_pacer
	$(BUILD)/hoststream/test_pacer

$(BUILD)/MLStream: $(MLSTREAM_OBJ)
# -lmieee: el nucleo usa float/double (como MLCore).
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(MLSTREAM_OBJ) -lmieee

# ---- Moonlight: el programa, con ACTION STREAM (paso J4b, 0.1.62) ---------------------------------------
# Las preferencias y el cargador de plugins (MOONLIGHT_OBJ, que ya incluye plugin.o) mas lo mismo que MLStream:
# nucleo, nanors, capa con nucleo, ENet, red, TLS, emparejamiento y la sesion (src/stream/). main.c no usa Limelight.h
# (solo session.h), asi que se compila con las opciones de siempre; depende de las cabeceras de la sesion.
# DISCOVER_OBJ: la busqueda de servidores por mDNS (M3c, 0.1.121): mdns.c (puro) y discover.c (sockets, se compila como el resto de src/net).
DISCOVER_OBJ = $(BUILD)/net_mdns.o $(BUILD)/net_discover.o
MOONLIGHT_ALL_OBJ = $(MOONLIGHT_OBJ) $(CORE_OBJ) $(NANORS_OBJ) $(CPLAT_OBJ) $(ENET_OBJ_LIB) $(NET_OBJ) $(DISCOVER_OBJ) $(TLS_OBJ) $(PAIR_OBJ) $(PAIRFLOW_OBJ) $(STREAM_OBJ)

$(BUILD)/main.o: $(STREAM_HDR)
$(BUILD)/gui_main.o: $(STREAM_HDR) src/net/discover.h src/net/mdns.h src/servers_text.h
$(BUILD)/gui_deps.o: src/gui_deps.h src/stream/mlloc.h src/stream/mlstrings.h

$(BUILD)/Moonlight: $(MOONLIGHT_ALL_OBJ)
# -lmieee: el nucleo usa float/double (como MLStream).
	$(CC) $(TARGET) -cpu=$(CPU) -v -o $@ $(MOONLIGHT_ALL_OBJ) -lmieee

# hostpair: src/pair/ en el PC contra OpenSSL de verdad (tests/host/pair/shim sustituye a
# amissl_min.h y a dos.library). Necesita libssl-dev; en MSYS2: pacman -S mingw-w64-x86_64-openssl.
hostpair:
	mkdir -p $(BUILD)/hostpair
	$(HOSTCC) -std=c99 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wno-deprecated-declarations \
		-Itests/host/pair/shim -Isrc/pair tests/host/pair/test_pair.c tests/host/pair/shim_dos.c \
		src/pair/mlhex.c src/pair/mlserverkey.c src/pair/mlpki.c src/pair/mlident.c -lcrypto -o $(BUILD)/hostpair/test_pair
	$(BUILD)/hostpair/test_pair
	$(HOSTCC) -std=c99 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wno-deprecated-declarations \
		-Itests/host/pair/shim -Isrc/pair tests/host/pair/test_pairflow.c tests/host/pair/shim_dos.c \
		src/pair/mlhex.c src/pair/mlserverkey.c src/pair/mlpki.c src/pair/mlident.c src/pair/mlpair.c src/net/mlxml.c \
		-lcrypto -o $(BUILD)/hostpair/test_pairflow
	$(BUILD)/hostpair/test_pairflow

# hosttls: ML_TlsOpen / ML_HttpExchange (src/net/mltls.c, mlhttp_xchg.c) contra un servidor TLS de
# verdad hecho con OpenSSL en un hilo, que exige certificado de cliente (tests/host/net/test_tls.c;
# tests/host/net/shim/amissl_min.h sustituye a amissl_min.h). Necesita libssl-dev (-lssl -lcrypto).
hosttls:
	mkdir -p $(BUILD)/hosttls
	$(HOSTCC) -std=c99 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -Wall -Wextra -Wno-deprecated-declarations \
		-Itests/host/net/shim -Isrc/net tests/host/net/test_tls.c src/net/mltls.c src/net/mlhttp_xchg.c \
		src/net/mlhttp_parse.c -lssl -lcrypto -lpthread -o $(BUILD)/hosttls/test_tls
	$(BUILD)/hosttls/test_tls

# hostplat: bswap y macros de atomicas en el PC (un solo hilo). No sustituye a MLPlat.
hostplat:
	mkdir -p $(BUILD)/hostplat
	$(HOSTCC) -std=gnu99 -Wall -Wextra -Itests/host/plat/shim -Icore/amiga -Isrc/plat \
		tests/host/plat/test_plat.c src/plat/plat_atomic.c -o $(BUILD)/hostplat/test_plat
	$(BUILD)/hostplat/test_plat

# hostinput: la logica de intuition.mlplug (tabla de teclas, salir, soltar
# teclas al perder el activo...) con una cola de mensajes simulada. Ver
# tests/host/input/test_input.c. No sustituye a MLInput en el Amiga.

hostinput:
	mkdir -p $(BUILD)/hostinput
	cp plugins/intuition/in_plugin.c plugins/intuition/in_keymap.c plugins/intuition/in_internal.h $(BUILD)/hostinput/
	cp tests/host/input/in_calls.h $(BUILD)/hostinput/
	$(HOSTCC) -std=gnu99 -w -D__VBCC__ '-D__reg(x)=' -Itests/host/input/shim -Iinclude -I$(BUILD)/hostinput \
		-Itests/host/input tests/host/input/test_input.c $(BUILD)/hostinput/in_plugin.c $(BUILD)/hostinput/in_keymap.c \
		-o $(BUILD)/hostinput/test_input
	$(BUILD)/hostinput/test_input

# hostll: la traduccion de lowlevel.mlplug (plugins/lowlevel/ll_map.h) en el PC. No prueba la lectura de lowlevel.library.
hostll:
	mkdir -p $(BUILD)/hostll
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/input/test_llmap.c -o $(BUILD)/hostll/test_llmap
	$(BUILD)/hostll/test_llmap

# hostgip: la logica de gip.mlplug (plugins/gip/gip_map.h) en el PC. No prueba la comunicacion con Neptune ni el mando.
hostgip:
	mkdir -p $(BUILD)/hostgip
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic tests/host/input/test_gipmap.c -o $(BUILD)/hostgip/test_gipmap
	$(BUILD)/hostgip/test_gipmap

# ---- Preparar lo que se pasa al Amiga --------------------------------------------------
#
# release/ se rehace entera cada vez, para que nunca quede dentro un binario
# de una compilacion anterior.

release: all
	rm -rf $(RELEASE)
	mkdir -p $(DRAWER)/Plugins $(DRAWER)/catalogs
	$(foreach f,$(PROGRAMS),cp $(f) $(DRAWER)/ ;)
	$(foreach f,$(PLUGINS),cp $(f) $(DRAWER)/Plugins/ ;)
	$(foreach f,$(LIBS),cp $(f) $(DRAWER)/libs/ ;)
	$(foreach f,$(CATALOGS),cp $(f) $(DRAWER)/catalogs/ ;)
	cp catalogs/Moonlight.cd catalogs/english.ct catalogs/deutsch.ct catalogs/francais.ct catalogs/italiano.ct $(DRAWER)/catalogs/
	$(foreach f,$(TEXTS),cp $(f) $(DRAWER)/ ;)
	mkdir -p $(DRAWER)/Docs $(DRAWER)/Catalogs/Source
	cp $(DOCFILES) $(DRAWER)/Docs/
	cp catalogs/Moonlight.cd catalogs/english.ct release-files/catalog-source/* $(DRAWER)/Catalogs/Source/
	mkdir -p $(DRAWER)/Install
	cp -r release-files/Install/. $(DRAWER)/Install/
	@if [ -d release-files/icons ]; then cp -r release-files/icons/. $(DRAWER)/; else echo "AVISO: no hay release-files/icons/ (los iconos no se han puesto)"; fi
	cp release-files/drawer/Moonlight.info $(RELEASE)/Moonlight.info
	@if [ -d Catalogs ]; then cp -r Catalogs/. $(DRAWER)/Catalogs/; else echo "AVISO: no hay Catalogs/ (ejecuta tools/MakeCatalogs en el Amiga y copia el resultado aqui)"; fi
	@echo "== Contenido de $(RELEASE)/ =="
	@find $(RELEASE) -type f | sort
	@echo "== Moonlight $(VERSION): release preparada en $(RELEASE)/ =="

# ---- La release publica -------------------------------------------------------------------
#
# public/ lleva solo lo que hace falta para usar el programa: Moonlight, los plugins, los catalogos compilados, el instalador
# (un script por idioma), las guias y los leeme de cada idioma, los iconos. No lleva los programas de prueba
# (MLPlay, MLCore...), ni los .cd/.ct de los catalogos, ni el CHANGELOG ni los .md internos. release/ sigue siendo la interna.

public: all
	rm -rf $(PUBLIC)
	mkdir -p $(PUBDRAWER)/Plugins $(PUBDRAWER)/Install
	cp $(BUILD)/Moonlight $(PUBDRAWER)/
	$(foreach f,$(PLUGINS),cp $(f) $(PUBDRAWER)/Plugins/ ;)
	$(foreach f,$(LIBS),cp $(f) $(PUBDRAWER)/libs/ ;)
	mkdir -p $(PUBDRAWER)/Docs $(PUBDRAWER)/Catalogs/Source
	cp $(DOCFILES) $(PUBDRAWER)/Docs/
	cp catalogs/Moonlight.cd catalogs/english.ct release-files/catalog-source/* $(PUBDRAWER)/Catalogs/Source/
	cp -r release-files/Install/. $(PUBDRAWER)/Install/
	@if [ -d release-files/icons ]; then cp -r release-files/icons/. $(PUBDRAWER)/; else echo "AVISO: no hay release-files/icons/ (los iconos no se han puesto)"; fi
	cp release-files/drawer/Moonlight.info $(PUBLIC)/Moonlight.info
	@if [ -d Catalogs ]; then cp -r Catalogs/. $(PUBDRAWER)/Catalogs/; else echo "AVISO: no hay Catalogs/ (ejecuta tools/MakeCatalogs en el Amiga y copia el resultado aqui)"; fi
	@echo "== Contenido de $(PUBLIC)/ =="
	@find $(PUBLIC) -type f | sort
	@echo "== Moonlight $(VERSION): release publica preparada en $(PUBLIC)/ =="

# ---- Limpiar ---------------------------------------------------------------------------

clean:
	rm -rf $(BUILD) $(RELEASE) $(PUBLIC) $(LOGFILE)

endif # LOG_OUTER
