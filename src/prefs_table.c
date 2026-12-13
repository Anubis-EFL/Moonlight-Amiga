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
 * prefs_table.c - la tabla de preferencias: que preferencias hay, de que
 * tipo son, entre que limites y con que valor por omision.
 *
 * Es la unica lista de preferencias del programa. Todo lo demas (leer el
 * fichero, la linea de ordenes, el editor de un plugin de interfaz) recorre
 * esta tabla y no sabe nada de una preferencia concreta.
 *
 * Para anadir una preferencia: un identificador nuevo en
 * include/moonlight/prefs.h (con numero que nunca se haya usado), una fila
 * aqui y una fila en docs/PREFERENCIAS.md. Nada mas.
 *
 * Los identificadores y los nombres publicados no se cambian nunca.
 */
#include <moonlight/prefs.h>

#include "mlprefs.h"

/* ---- Opciones de las preferencias de tipo MLPT_Choice ------------------------------ */

static const struct MLPrefChoice choices_codec[] = {
	{MLPV_CodecAuto, "auto"},
	{MLPV_CodecH264, "h264"},
	{MLPV_CodecH265, "h265"},
};

static const struct MLPrefChoice choices_log[] = {
	{MLPV_LogOff, "off"},
	{MLPV_LogEvents, "events"},
	{MLPV_LogAll, "all"},
};

static const struct MLPrefChoice choices_channels[] = {
	{2, "2"},
	{6, "6"},
	{8, "8"},
};

static const struct MLPrefChoice choices_depth[] = {
	{16, "16"},
	{32, "32"},
};

static const struct MLPrefChoice choices_padstick[] = {
	{MLPV_PadStickDpad, "dpad"},
	{MLPV_PadStickLeft, "left"},
	{MLPV_PadStickBoth, "both"},
};

static const struct MLPrefChoice choices_remote[] = {
	{MLPV_RemoteAuto, "auto"},
	{MLPV_RemoteNo, "no"},
	{MLPV_RemoteYes, "yes"},
};

/*
 * Propuestas por omision para las preferencias de plugin: los nombres que el proyecto prevee. Antes de abrir un editor el programa
 * las sustituye, en la copia de trabajo, por los plugins que de verdad hay en PROGDIR:Plugins (MLP_SetPluginNames; docs/PREFERENCIAS.md 4b).
 */
static const struct MLPrefChoice choices_ahiunit[] = {
	{0, "0"},
	{1, "1"},
	{2, "2"},
	{3, "3"},
};

static const CONST_STRPTR sug_video[] = {"videocodec", 0};
static const CONST_STRPTR sug_audio[] = {"ahi", "paula", 0};
static const CONST_STRPTR sug_input[] = {"intuition", 0};
static const CONST_STRPTR sug_pad[] = {"gip", "lowlevel", 0};
static const CONST_STRPTR sug_gui[] = {"mui", "reaction", 0};

#define COUNT_OF(a) ((ULONG)(sizeof(a) / sizeof((a)[0])))

/* ---- La tabla --------------------------------------------------------------------------- */

/*
 * Columnas: Size, Id, Type, Group, Name, Min, Max, Default, DefaultString,
 * MaxLength, Choices, NumChoices, Suggestions, Flags, PluginKind (0.1.110; las filas que no los dan, los llevan a 0).
 */
static const struct MLPrefDesc table[] = {
	{sizeof(struct MLPrefDesc), MLPID_HostAddress, MLPT_String, MLPG_Host, "host.address", 0, 0, 0, "", 255, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_HostPort, MLPT_Number, MLPG_Host, "host.port", 1, 65535, 47989, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_App, MLPT_String, MLPG_Host, "host.app", 0, 0, 0, "Desktop", 127, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_ModuleVideo, MLPT_String, MLPG_Video, "module.video", 0, 0, 0, "auto", 31, 0, 0, sug_video, MLPF_PluginList, MLMK_Video},
	{sizeof(struct MLPrefDesc), MLPID_VideoWidth, MLPT_Number, MLPG_Video, "video.width", 640, 1920, 1920, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoHeight, MLPT_Number, MLPG_Video, "video.height", 360, 1080, 1080, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoFps, MLPT_Number, MLPG_Video, "video.fps", 10, 120, 60, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoBitrate, MLPT_Number, MLPG_Video, "video.bitrate", 0, 150000, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoCodec, MLPT_Choice, MLPG_Video, "video.codec", 0, 0, MLPV_CodecAuto, 0, 0, choices_codec, COUNT_OF(choices_codec), 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoDisplayID, MLPT_Number, MLPG_Video, "video.displayid", -1, 2147483647, -1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoWindowed, MLPT_Bool, MLPG_Video, "video.windowed", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoKeepAspect, MLPT_Bool, MLPG_Video, "video.keepaspect", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoDepth, MLPT_Choice, MLPG_Video, "video.depth", 0, 0, 32, 0, 0, choices_depth, COUNT_OF(choices_depth), 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoLowLatency, MLPT_Bool, MLPG_Video, "video.lowlatency", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_VideoPacing, MLPT_Bool, MLPG_Video, "video.pacing", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_ModuleAudio, MLPT_String, MLPG_Audio, "module.audio", 0, 0, 0, "paula", 31, 0, 0, sug_audio, MLPF_PluginList | MLPF_AllowOff, MLMK_Audio},
	{sizeof(struct MLPrefDesc), MLPID_AudioChannels, MLPT_Choice, MLPG_Audio, "audio.channels", 0, 0, 2, 0, 0, choices_channels, COUNT_OF(choices_channels), 0},
	{sizeof(struct MLPrefDesc), MLPID_AudioAHIMode, MLPT_Choice, MLPG_Audio, "audio.ahiunit", 0, 0, 0, 0, 0, choices_ahiunit, COUNT_OF(choices_ahiunit), 0},
	{sizeof(struct MLPrefDesc), MLPID_AudioAHISwap, MLPT_Bool, MLPG_Audio, "audio.ahiswap", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_AudioPlayOnHost, MLPT_Bool, MLPG_Audio, "audio.playonhost", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_AudioVolume, MLPT_Number, MLPG_Audio, "audio.volume", 0, 100, 100, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_AudioOutputRate, MLPT_Number, MLPG_Audio, "audio.outputrate", 0, 48000, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_AudioHighQuality, MLPT_Bool, MLPG_Audio, "audio.highquality", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_ModuleInput, MLPT_String, MLPG_Input, "module.input", 0, 0, 0, "auto", 31, 0, 0, sug_input, MLPF_PluginList | MLPF_AllowOff, MLMK_Input},
	{sizeof(struct MLPrefDesc), MLPID_ModulePad, MLPT_String, MLPG_Input, "module.pad", 0, 0, 0, "auto", 31, 0, 0, sug_pad, MLPF_PluginList | MLPF_AllowOff, MLMK_Pad},
	{sizeof(struct MLPrefDesc), MLPID_InputViewOnly, MLPT_Bool, MLPG_Input, "input.viewonly", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_InputGrabMouse, MLPT_Bool, MLPG_Input, "input.grabmouse", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_InputPadDead, MLPT_Number, MLPG_Input, "input.paddead", 0, 50, 8, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_InputPadStick, MLPT_Choice, MLPG_Input, "input.padstick", 0, 0, MLPV_PadStickDpad, 0, 0, choices_padstick, COUNT_OF(choices_padstick), 0},
	{sizeof(struct MLPrefDesc), MLPID_NetPacketSize, MLPT_Number, MLPG_Network, "net.packetsize", 512, 1472, 1392, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_NetRemote, MLPT_Choice, MLPG_Network, "net.remote", 0, 0, MLPV_RemoteAuto, 0, 0, choices_remote, COUNT_OF(choices_remote), 0},
	{sizeof(struct MLPrefDesc), MLPID_NetDiscover, MLPT_Bool, MLPG_Network, "net.discover", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_ModuleGui, MLPT_String, MLPG_Modules, "module.gui", 0, 0, 0, "auto", 31, 0, 0, sug_gui, MLPF_PluginList, MLMK_Gui},
	{sizeof(struct MLPrefDesc), MLPID_KeyDir, MLPT_String, MLPG_Misc, "misc.keydir", 0, 0, 0, "ENVARC:Moonlight/keys", 255, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_QuitAppAfter, MLPT_Bool, MLPG_Misc, "misc.quitappafter", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_OptimizeGame, MLPT_Bool, MLPG_Misc, "misc.optimizegame", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_Verbose, MLPT_Number, MLPG_Misc, "misc.verbose", 0, 2, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_ShowStats, MLPT_Bool, MLPG_Misc, "misc.showstats", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_StatsOverlay, MLPT_Bool, MLPG_Misc, "misc.overlay", 0, 1, 0, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_PriAudio, MLPT_Number, MLPG_Misc, "stream.pri.audio", -5, 10, 4, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_PriVideo, MLPT_Number, MLPG_Misc, "stream.pri.video", -5, 10, 3, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_PriMain, MLPT_Number, MLPG_Misc, "stream.pri.main", -5, 10, 3, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_ConnWarn, MLPT_Bool, MLPG_Misc, "stream.connwarn", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_QuickPrefs, MLPT_Bool, MLPG_Misc, "misc.quickprefs", 0, 1, 1, 0, 0, 0, 0, 0},
	{sizeof(struct MLPrefDesc), MLPID_LogLevel, MLPT_Choice, MLPG_Misc, "misc.log", 0, 0, MLPV_LogOff, 0, 0, choices_log, COUNT_OF(choices_log), 0},
	{sizeof(struct MLPrefDesc), MLPID_ArtDir, MLPT_String, MLPG_Misc, "misc.artdir", 0, 0, 0, "ENVARC:Moonlight/Art", 255, 0, 0, 0},
};

const struct MLPrefDesc *MLP_GetTable(ULONG *count)
{
	if (count)
		*count = COUNT_OF(table);
	return table;
}
