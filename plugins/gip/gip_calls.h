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
 * gip_calls.h - las llamadas a neptune.library que usa gip.mlplug, escritas a mano para vbcc con los registros de
 * neptune.sfd (mismo metodo que ll_calls.h). Desplazamientos: ##bias 30, 6 bytes por funcion, contados en el orden de
 * temp/neptune-usb-stack/neptune.library/neptune.sfd (cada linea ==varargs va seguida de UN solo stub que no ocupa posicion; las funciones sin stub siguen contando). 0.1.103: las cinco
 * desde psdClaimAppBindingA estaban 6 bytes por debajo. Etiquetas y constantes: copia de
 * include/libraries/neptune.h de Neptune 6.3 (el SDK de Neptune no esta en las rutas de inclusion de los plugins; si
 * se define GIP_CHECK_NEPTUNE_H se incluye y se comprueba en compilacion que los valores coinciden).
 *
 * Solo estas funciones (docs/MANDOS_GIP.md 2): buscar, reclamar, abrir pipes, enviar/comprobar/esperar, cerrar.
 */
#ifndef GIP_CALLS_H
#define GIP_CALLS_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <utility/tagitem.h>

extern struct Library *NeptuneBase;

/* -48 */ void ML_psdLockReadPBase(__reg("a6") struct Library *b) = "\tjsr\t-48(a6)";
/* -54 */ void ML_psdUnlockPBase(__reg("a6") struct Library *b) = "\tjsr\t-54(a6)";
/* -66 */ void ML_psdDelayMS(__reg("a6") struct Library *b, __reg("d0") ULONG ms) = "\tjsr\t-66(a6)";
/* -126 */ APTR ML_psdGetNextDevice(__reg("a6") struct Library *b, __reg("a0") APTR pd) = "\tjsr\t-126(a6)";
/* -132 */ LONG ML_psdGetAttrsA(__reg("a6") struct Library *b, __reg("d0") ULONG type, __reg("a0") APTR obj, __reg("a1") struct TagItem *tags) = "\tjsr\t-132(a6)";
/* -138 */ LONG ML_psdSetAttrsA(__reg("a6") struct Library *b, __reg("d0") ULONG type, __reg("a0") APTR obj, __reg("a1") struct TagItem *tags) = "\tjsr\t-138(a6)";
/* -144 */ APTR ML_psdAllocPipe(__reg("a6") struct Library *b, __reg("a0") APTR pd, __reg("a1") struct MsgPort *mp, __reg("a2") APTR pep) = "\tjsr\t-144(a6)";
/* -150 */ APTR ML_psdFreePipe(__reg("a6") struct Library *b, __reg("a1") APTR pp) = "\tjsr\t-150(a6)";
/* -168 */ void ML_psdSendPipe(__reg("a6") struct Library *b, __reg("a1") APTR pp, __reg("a0") APTR data, __reg("d0") ULONG len) = "\tjsr\t-168(a6)";
/* -174 */ void ML_psdAbortPipe(__reg("a6") struct Library *b, __reg("a1") APTR pp) = "\tjsr\t-174(a6)";
/* -180 */ LONG ML_psdWaitPipe(__reg("a6") struct Library *b, __reg("a1") APTR pp) = "\tjsr\t-180(a6)";
/* -186 */ ULONG ML_psdGetPipeActual(__reg("a6") struct Library *b, __reg("a1") APTR pp) = "\tjsr\t-186(a6)";
/* -192 */ LONG ML_psdGetPipeError(__reg("a6") struct Library *b, __reg("a1") APTR pp) = "\tjsr\t-192(a6)";
/* -270 */ APTR ML_psdClaimAppBindingA(__reg("a6") struct Library *b, __reg("a1") struct TagItem *tags) = "\tjsr\t-270(a6)";
/* -276 */ APTR ML_psdReleaseAppBinding(__reg("a6") struct Library *b, __reg("a0") APTR pab) = "\tjsr\t-276(a6)";
/* -396 */ APTR ML_psdFindInterfaceA(__reg("a6") struct Library *b, __reg("a0") APTR pd, __reg("a2") APTR pif, __reg("a1") struct TagItem *tags) = "\tjsr\t-396(a6)";
/* -402 */ APTR ML_psdFindEndpointA(__reg("a6") struct Library *b, __reg("a0") APTR pif, __reg("a2") APTR pep, __reg("a1") struct TagItem *tags) = "\tjsr\t-402(a6)";
/* -426 */ APTR ML_psdCheckPipe(__reg("a6") struct Library *b, __reg("a1") APTR pp) = "\tjsr\t-426(a6)";

#define psdLockReadPBase() ML_psdLockReadPBase(NeptuneBase)
#define psdUnlockPBase() ML_psdUnlockPBase(NeptuneBase)
#define psdDelayMS(ms) ML_psdDelayMS(NeptuneBase, (ms))
#define psdGetNextDevice(pd) ML_psdGetNextDevice(NeptuneBase, (pd))
#define psdGetAttrsA(t, o, tags) ML_psdGetAttrsA(NeptuneBase, (t), (o), (tags))
#define psdAllocPipe(pd, mp, pep) ML_psdAllocPipe(NeptuneBase, (pd), (mp), (pep))
#define psdFreePipe(pp) ML_psdFreePipe(NeptuneBase, (pp))
#define psdSendPipe(pp, d, l) ML_psdSendPipe(NeptuneBase, (pp), (d), (l))
#define psdAbortPipe(pp) ML_psdAbortPipe(NeptuneBase, (pp))
#define psdWaitPipe(pp) ML_psdWaitPipe(NeptuneBase, (pp))
#define psdGetPipeActual(pp) ML_psdGetPipeActual(NeptuneBase, (pp))
#define psdGetPipeError(pp) ML_psdGetPipeError(NeptuneBase, (pp))
#define psdClaimAppBindingA(tags) ML_psdClaimAppBindingA(NeptuneBase, (tags))
#define psdReleaseAppBinding(pab) ML_psdReleaseAppBinding(NeptuneBase, (pab))
#define psdFindInterfaceA(pd, pif, tags) ML_psdFindInterfaceA(NeptuneBase, (pd), (pif), (tags))
#define psdFindEndpointA(pif, pep, tags) ML_psdFindEndpointA(NeptuneBase, (pif), (pep), (tags))
#define psdCheckPipe(pp) ML_psdCheckPipe(NeptuneBase, (pp))
#define psdSetAttrsA(type, obj, tags) ML_psdSetAttrsA(NeptuneBase, (type), (obj), (tags))

/* ---- constantes de neptune.h (6.3) ---------------------------------------------------------------------- */
#define GN_PGA_DEVICE 0x04UL
#define GN_ABA_Dummy (TAG_USER + 666)
#define GN_ABA_ReleaseHook (GN_ABA_Dummy + 0x01)
#define GN_ABA_Device (GN_ABA_Dummy + 0x02)
#define GN_ABA_UserData (GN_ABA_Dummy + 0x03)
#define GN_ABA_ForceRelease (GN_ABA_Dummy + 0x10)
#define GN_DA_Dummy (TAG_USER + 42)
#define GN_DA_HasAppBinding (GN_DA_Dummy + 0x06)
#define GN_DA_IsDead (GN_DA_Dummy + 0x08)
#define GN_PGA_INTERFACE 0x06UL
#define GN_DA_Config (GN_DA_Dummy + 0x09)
#define GN_DA_NumConfigs (GN_DA_Dummy + 0x11)
#define GN_DA_Class (GN_DA_Dummy + 0x15)
#define GN_DA_VendorID (GN_DA_Dummy + 0x19)
#define GN_DA_ProductID (GN_DA_Dummy + 0x1a)
#define GN_IFA_Dummy (TAG_USER + 4711)
#define GN_IFA_Class (GN_IFA_Dummy + 0x12)
#define GN_IFA_SubClass (GN_IFA_Dummy + 0x13)
#define GN_IFA_Protocol (GN_IFA_Dummy + 0x14)
#define GN_EA_Dummy (TAG_USER + 1138)
#define GN_EA_IsIn (GN_EA_Dummy + 0x01)
#define GN_EA_TransferType (GN_EA_Dummy + 0x11)
#define GN_EP_INTERRUPT 3 /* bmAttributes de USB 2.0, tabla 9-13 */
/* 0.1.105, solo diagnostico (include/libraries/neptune.h; todos se escriben como ULONG, comprobado en neptune.library.c) */
#define GN_PGA_HARDWARE 0x03UL
#define GN_PGA_ENDPOINT 0x07UL
#define GN_PGA_PIPE 0x09UL
#define GN_PPA_Dummy (TAG_USER + 1234)
#define GN_PPA_AllowRuntPackets (GN_PPA_Dummy + 0x0a)
#define GN_DA_IsLowspeed (GN_DA_Dummy + 0x01)
#define GN_DA_IsHighspeed (GN_DA_Dummy + 0x07)
#define GN_DA_IsSuspended (GN_DA_Dummy + 0x0a)
#define GN_DA_Address (GN_DA_Dummy + 0x10)
#define GN_DA_Hardware (GN_DA_Dummy + 0x1e)
#define GN_DA_AtHubPortNumber (GN_DA_Dummy + 0x26)
#define GN_DA_NeedsSplitTrans (GN_DA_Dummy + 0x27)
#define GN_DA_LowPower (GN_DA_Dummy + 0x32)
#define GN_DA_IsSuperspeed (GN_DA_Dummy + 0x44)
#define GN_IFA_InterfaceNum (GN_IFA_Dummy + 0x10)
#define GN_IFA_AlternateNum (GN_IFA_Dummy + 0x11)
#define GN_EA_EndpointNum (GN_EA_Dummy + 0x10)
#define GN_EA_MaxPktSize (GN_EA_Dummy + 0x12)
#define GN_EA_Interval (GN_EA_Dummy + 0x13)
#define GN_HA_Dummy (TAG_USER + 0x2612)
#define GN_HA_DeviceName (GN_HA_Dummy + 0x10)
#define GN_HA_DeviceUnit (GN_HA_Dummy + 0x11)
#define GN_HA_ProductName (GN_HA_Dummy + 0x12)
#define GN_HA_DriverVersion (GN_HA_Dummy + 0x18)
#define GN_HA_ContextBackend (GN_HA_Dummy + 0x1a)

#ifdef GIP_CHECK_NEPTUNE_H
#include <libraries/neptune.h>
typedef char gn_chk1[(GN_ABA_ReleaseHook == ABA_ReleaseHook && GN_ABA_Device == ABA_Device && GN_ABA_ForceRelease == ABA_ForceRelease) ? 1 : -1];
typedef char gn_chk2[(GN_IFA_Class == IFA_Class && GN_IFA_SubClass == IFA_SubClass && GN_IFA_Protocol == IFA_Protocol) ? 1 : -1];
typedef char gn_chk3[(GN_EA_IsIn == EA_IsIn && GN_EA_TransferType == EA_TransferType && GN_DA_HasAppBinding == DA_HasAppBinding) ? 1 : -1];
typedef char gn_chk4[(GN_PGA_DEVICE == PGA_DEVICE && GN_DA_IsDead == DA_IsDead) ? 1 : -1];
#endif

#endif /* GIP_CALLS_H */
