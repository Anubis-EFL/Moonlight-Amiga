[![en](https://img.shields.io/badge/lang-en-red.svg)](README-en.md) [![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](COPYING)

# Moonlight-Amiga

Cliente de Moonlight para Amiga, compatible con Sunshine: permite usar el escritorio y jugar a los juegos de un PC en remoto desde el Amiga, con imagen y sonido en baja latencia.

**Advertencia:** necesita un Amiga con PiStorm32 y PI4/CM4 con Emu68 1.1 beta.

Las pruebas han sido en un A1200 con PiStorm32 y CM4 con Emu68 1.1 beta, por cable, contra un PC con Sunshine. Con GeForce Experience debería funcionar también, pero no lo he probado.

## Qué hace

- Empareja con el servidor y muestra sus aplicaciones.
- Lanza la sesión a pantalla completa o en una ventana del Workbench.
- Sonido por Paula o por AHI.
- Vídeo H.264 y H.265: con `video.codec=auto` (por omisión) se elige H.265 si el servidor y `rpivid.codec` lo ofrecen, y si no H.264; `h264` y `h265` lo fijan.
- Registro de depuración apagado por omisión, con tres niveles (`misc.log`).
- Teclado y ratón.
- Puerto ARexx.
- Interfaz en MUI o ReAction, con soporte de locales.

## Requisitos

En el Amiga:

- PiStorm32 con PI4/CM4 con Emu68 1.1 beta.
- AmigaOS 3.x, Picasso96 y Workbench a 32 bits.
- Una pila TCP/IP con bsdsocket.library. Probado con Roadshow y con Miami.
- En el `config.txt` de la Pi:
  ```
  dtoverlay=videocore,mem=64
  dtoverlay=cma,size=16
  ```
  La primera es la memoria de vídeo de Picasso96: 1080p a 32 bits necesita 64 MB para el triple buffer. La segunda es la memoria contigua del decodificador.
- Instalado: videocodec.library 0.5 o superior, con videocore.codec y vchiq.device (emu68-driver-stack).
- Opcional, solo para H.265: `rpivid.codec` (emu68-driver-stack).
- Picasso96API.library.
- AmiSSL v6 (6.1).
- opusfile.library 1.0.
- MUI 3.8 o ReAction (AmigaOS 3.2): la interfaz.
- Guigfx.mcc y png.datatype: las carátulas.
- AHI: solo para el sonido por AHI.
- lowlevel.library: los mandos de los puertos del Amiga.
- Neptune: para los dispositivos USB (mando, teclado, ratón).

No he probado versiones mínimas: usé las más recientes de cada cosa.

En el PC:

- Sunshine (probado con la 7.1.431). Para H.265, un servidor que ofrezca HEVC.
- Misma red que el Amiga. Probado por cable y por Wi-Fi.
- Puertos abiertos en el cortafuegos: TCP 47984, 47989, 47990 y 48010; UDP 47998, 47999 y 48000. Para encontrar el servidor solo, mDNS (UDP 5353).

## Mandos

Plugin GIP, el protocolo de los mandos de Xbox One y compatibles, con la pila USB Neptune. Probado solo con el modelo 1537 y Neptune 6.3, con vibración.

Plugin de `lowlevel.library` (joysticks y mandos de Amiga): no está probado.

## Límites

- En ventana a 1080p puede haber tearing y más uso de CPU.
- El teclado se manda por posición, con los símbolos del PC.
- Para desemparejar hay que borrar el cliente en la web de Sunshine.

## Novedades de la 0.5

- El audio y el vídeo van en su propia tarea en vez de la principal.
- Nueva opción (`audio.ahiswap`) para intercambiar los canales izquierdo y derecho en AHI.
- Con la interfaz MUI, el vídeo en ventana sigue a la ventana principal si esta cambia de pantalla, sin parar la decodificación.
- Cambios cosméticos menores.

## Novedades de la 0.4

- Soporte de H.265. `video.codec=auto` lo elige si el servidor y `rpivid.codec` lo ofrecen; si no, H.264.
- Estadísticas con el códec activo.
- Registro apagado por omisión: `misc.log` = `off`, `events` o `all`.
- Aviso de mala conexión en ventana sin ventana emergente.

Detalle en [CHANGELOG.md](CHANGELOG.md).

## Código fuente y descargas

Código fuente, avisos de errores y versiones (`.lha`): <https://github.com/anubis-efl/Moonlight-Amiga>

## Créditos

Dirección y pruebas: Anubis. Código: Claude.

## Agradecimientos

Gracias a Claude Schwarz y a Michal Schulz, por crear PiStorm y Emu68, y a todos los que colaboran con ellos.

A 70lk13n y Ferrán García.

A rondoval, por `videocodec.library`, sus drivers y la pila USB Neptune, basada en Poseidon, de Chris Hodges y el AROS Development Team.

Al equipo de desarrollo de AmigaOS, por mantener el sistema vivo.

Sistema y gráficos:

- Alexander Kneer y Tobias Abt, por Picasso96.
- Stefan Stuntz, por MUI, y Thore Böckelmann y Jens Maus, que lo mantienen.
- Matthias Bethke, por Guigfx.mcc, y TEK neoscientists, por guigfx.library y render.library.

Red:

- Olaf Barthel, por Roadshow.
- Holger Kruse (Nordic Global), por Miami.
- AmiTCP/IP Group, por AmiTCP.
- AmiSSL Open Source Team, por AmiSSL.

Sonido:

- Martin Blom, por AHI.
- Xiph.Org, por libopus, libogg y opusfile, y Matthias Münch, por opusfile.library.

Moonlight:

- moonlight-stream, por moonlight-common-c.
- Lee Salzman, por ENet.
- Joseph Calderon, por nanors.

## Licencia

Moonlight-Amiga es software libre bajo la **Licencia Pública General de GNU, versión 3** (GPLv3): puedes usarlo, estudiarlo, modificarlo y compartirlo. Si distribuyes una versión modificada, tiene que seguir bajo la GPLv3 y ofrecer su código fuente. Se entrega tal cual, sin garantía. El texto completo está en [`COPYING`](COPYING).

Los componentes de terceros que se compilan junto con el programa mantienen su propia licencia:

| Componente | Licencia |
|---|---|
| moonlight-common-c | GPLv3 (con la excepción de tiendas de aplicaciones de su `LICENSE.txt`) |
| ENet | MIT |
| nanors | MIT |

Los avisos de copyright y los detalles están en [`NOTICE`](NOTICE).
