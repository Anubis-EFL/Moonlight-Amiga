# REACTION: el sabor de interfaz `reaction.mlplug`

Versión del documento: 0.2 (21.11.2026). La 0.1 era solo especificación; desde la **0.1.194** hay código: `plugins/reaction/` (`ra_plugin.c`, `ra_main.c`, `ra_glue.c`) con la **ventana principal** (apartado 9). **Sin compilar con vbcc ni probar en el Amiga.**

Fuentes leídas (NDK 3.2 del usuario): `Autodocs/window_cl.doc`, `layout_gc.doc`, `button_gc.doc`, `bitmap_ic.doc`, y las cabeceras de `Include_H/classes`, `gadgets`, `images`, `reaction`, `proto`, `inline` y los `FD/*_lib.fd` de cada clase. Lo que no está leído a fondo se marca **(sin leer)**.

## 1. Qué es y qué reglas cumple

Un plugin más de la clase GUI (`gui_plugin.h`, API 1.19): mismo contrato que `mui.mlplug`, mismas cinco funciones (`MLG_OpenTagList`, `Close`, `EditPrefsTagList`, `MessageTagList`, `MainRunTagList`/`MainStatusTagList`/`MainClose`). El programa no cambia: el usuario elige el sabor con `module.gui` (página Interfaz). Reglas del proyecto que se mantienen: el plugin solo dibuja y dice qué botón se pulsó; no toca disco ni red; sin retrollamadas hacia el programa; sin tareas propias; interfaces que solo crecen por el final.

ReAction son clases BOOPSI (en el NDK: `window.class`, `layout.gadget`, `button.gadget`…). Se abren como bibliotecas y se crean con `NewObjectA`. No se escribe ninguna clase propia.

## 2. Qué clase para cada cosa

| Necesidad | Clase (NDK 3.2) | Atributos clave (de las cabeceras) |
|---|---|---|
| Ventana | `window.class` | `WA_Title`, `WA_DragBar`, `WA_DepthGadget`, `WA_CloseGadget`, `WA_Activate`, `WA_PubScreen`; `WINDOW_Layout`, `WINDOW_Position` (`WPOS_CENTERSCREEN`), `WINDOW_NewMenu`, `WINDOW_SigMask`, `WINDOW_Window`, `WINDOW_GadgetHelp`+`WINDOW_HintInfo`; `WA_BusyPointer` |
| Distribución | `layout.gadget` | `LAYOUT_Orientation`, `LAYOUT_AddChild`, `LAYOUT_BevelStyle`, `LAYOUT_Label`, `LAYOUT_SpaceOuter/Inner`, `LAYOUT_EvenSize`, `LAYOUT_WeightBar`, `CHILD_Label`, `CHILD_WeightedWidth/Height`, `CHILD_MinWidth/MinHeight`, `CHILD_NominalSize`, `CHILD_CacheDomain`, `LAYOUT_ModifyChild`, `LAYOUT_RemoveChild`, `RethinkLayout()` |
| Botón | `button.gadget` | `GA_Text`, `GA_ID`, `GA_RelVerify`, `GA_Disabled`, `GA_Selected`+`GA_ToggleSelect`, `BUTTON_Justification`, `BUTTON_BevelStyle` |
| Casilla (lógico) | `checkbox.gadget` | `GA_Text`, `CHECKBOX_Checked` (= `GA_Selected`), `CHECKBOX_TextPlace` |
| Número | `integer.gadget` | `INTEGER_Number`, `INTEGER_Minimum`, `INTEGER_Maximum`, `INTEGER_MaxChars`, `INTEGER_Arrows` |
| Texto | `string.gadget` | `STRINGA_TextVal`, `STRINGA_MaxChars`, `STRINGA_MinVisible` |
| Opciones (choice y listas de plugins) | `chooser.gadget` | `CHOOSER_DropDown` o `CHOOSER_PopUp`, `CHOOSER_LabelArray`, `CHOOSER_Active` |
| Páginas del editor | `clicktab.gadget` + `layout` de páginas | `CLICKTAB_Labels`, `CLICKTAB_Current`, `CLICKTAB_PageGroup` **(la gestión de páginas con `page.gadget` está sin leer)** |
| Etiquetas | `label.image` | `LABEL_Text`, `LABEL_Justification` |
| Carátulas PNG | `bitmap.image` | `BITMAP_SourceFile` (usa datatypes, así que `png.datatype`) y **obligatorio** `BITMAP_Screen`; `BITMAP_Width/Height` para leer el tamaño |
| Separaciones | `space.gadget` | `SPACE_MinWidth/MinHeight` |
| Deslizador (volumen, zona muerta) | `slider.gadget` | `SLIDER_Min/Max/Level`, `SLIDER_Orientation` |
| Lista de servidores / aplicaciones | **por decidir** (ver 5) | `listbrowser.gadget` (columnas) o un grupo de botones |

El NDK marca como `OS4ONLY` varios atributos de `window.h` (`WINDOW_PopupGadget`, `WINDOW_JumpScreensMenu`, `WMHI_GADGETDOWN`…): **no se usan**. Solo lo que no lleva esa marca.

## 3. Cómo se atiende una ventana

- Se abre con `WM_OPEN` (macro `RA_OpenWindow`) y se cierra con `WM_CLOSE`; el objeto ventana lleva dentro el grupo raíz, y al destruir la ventana se destruye todo el árbol (no hay que liberar cada gadget).
- Las señales: `WINDOW_SigMask`. El programa ya las espera con `Wait()` (como con MUI en modo sesión: `MLGA_SigMaskPtr`).
- Los sucesos: `WM_HANDLEINPUT` (macro `RA_HandleInput`) en bucle hasta `WMHI_LASTMSG`; cada resultado trae clase (`WMHI_CLASSMASK`) y el `GA_ID` del gadget (`WMHI_GADGETMASK`): `WMHI_GADGETUP`, `WMHI_MENUPICK`, `WMHI_CLOSEWINDOW`, `WMHI_NEWSIZE`.
- Cada gadget lleva un `GA_ID` de nuestra tabla; el plugin lo traduce a `MLGX_*`.
- Cambiar un gadget con la ventana abierta: `SetGadgetAttrsA` (con ventana), nunca `SetAttrsA` a secas.

## 4. Editor de preferencias (`MLG_EditPrefsTagList`)

Mismo reparto que MUI (`mui_editor.c`): una página por grupo `MLPG_*` (Servidor no se muestra), un control por descripción:

| `MLPT_*` | Control | Notas |
|---|---|---|
| Number | `integer.gadget` con `INTEGER_Minimum/Maximum` | los límites están en la descripción; comprobar al leer, como hace MUI |
| Bool | `checkbox.gadget` | |
| Choice | `chooser.gadget` (desplegable) | etiquetas de `Choices` |
| String | `string.gadget` con `STRINGA_MaxChars` = `MaxLength` | con `MLPF_PluginList`, `chooser.gadget` con `Suggestions` + `auto` (+ `off`) |

Ayudas (rango, sugerencias): `WINDOW_HintInfo` con `WINDOW_GadgetHelp` **(sin leer el formato de `struct HintInfo`)**. Botones Usar / Guardar / Cancelar y el marcado de la preferencia rechazada (`MLGA_BadPref`) como en MUI. Resultado: `MLGR_Cancel/Use/Save`.

## 5. Ventana principal (`MLG_MainRunTagList`)

Se reproduce la misma ventana: servidores a la izquierda, aplicaciones a la derecha con barra de reparto, preferencias rápidas arriba, línea de estado abajo, menú Proyecto (Acerca de, Salir), botón Desconectar en sesión.

Correspondencias y **decisiones abiertas** (marcadas):
- Barra de reparto: `LAYOUT_WeightBar` / `CHILD_WeightBar` (cabeceras `layout.h`).
- Menú: `WINDOW_NewMenu` con una `struct NewMenu` persistente.
- Estado ocupado: `GA_Disabled` de los botones y `WA_BusyPointer`; en sesión, solo Desconectar habilitado.
- Preferencias rápidas: cinco `chooser.gadget` (`MLGQ_*`) con las etiquetas de `QuickLabel`, más Usar/Grabar.
- **Carátulas**: `bitmap.image` con `BITMAP_SourceFile` (datatypes) en cada ficha. **Ventaja: no hace falta `Guigfx.mcc`** (el sabor MUI sí lo usa). Sin leer a fondo: cómo reducir la imagen (MUI usa Guigfx para escalar); `bitmap.image` quizá no escale, y la reducción a 96x128 ya la hace el programa al descargar, así que bastaría.
- **Fichas en bloques de tres líneas (nombre; IP y puerto; estado)**: `listbrowser.gadget` no hace filas de varias líneas **(sin leer)**; opciones: (a) un botón por servidor con el texto de tres líneas **(sin comprobar que `button.gadget` admita saltos de línea)**, (b) tres columnas del `listbrowser`. **Pregunta para el usuario.**
- **Rejilla de aplicaciones que se adapta al ancho** (la `grid_layout` de MUI): ReAction no tiene gancho de distribución. Se puede rehacer el grupo al recibir `WMHI_NEWSIZE` (`LAYOUT_RemoveChild`/`AddChild` + `RethinkLayout`). Sin garantía de que quede igual de fluido; se haría en una segunda fase.
- Ventana que no se cierra y reabre con cada acción: igual que MUI (`MLG_MainStatusTagList`).

## 6. Compilación con vbcc

- El NDK 3.2 sí trae para vbcc los `proto/*.h` y `inline/*_protos.h` de cada clase (`proto/layout.h` tiene una rama `__VBCC__`), así que **no habría que escribir los stubs a mano** como en MUI. Pendiente de comprobar compilando.
- Las macros de `reaction_macros.h` (`LayoutObject`, `ButtonObject`, `End`…) se expanden a `NewObject(...)` con argumentos variables: el plugin necesita `NewObject` de `amiga.lib` o, mejor, un `NewObjectA` propio con el truco de `mui_glue.c` (FD de `NewObjectA(classPtr,classID,tagList)(a0/a1/a2)` en `intuition_lib.fd`).
- Hay que abrir cada biblioteca de clase antes de crear objetos: `window.class` necesita `layout.gadget`. Los nombres de fichero exactos (`gadgets/layout.gadget`, etc.) y la versión mínima **(sin confirmar: miro en los ejemplos del NDK o en tu `SYS:Classes`)**. Si falta alguna, `MLG_OpenTagList` falla con un mensaje claro y el programa cae al sabor MUI.
- Sin tareas ni retrollamadas propias: las únicas funciones llamadas por el sistema serían los `Hook` de ayuda, que no son necesarias en la primera versión.

## 7. Plan por pasos (cada uno una versión, sin compilar ni probar hasta que el usuario lo haga)

1. **R1**: esqueleto `reaction.mlplug` (`GetInfo`, `Open`/`Close`, `Message`) y regla del Makefile. Se prueba abriendo un aviso.
2. **R2**: editor de preferencias.
3. **R3**: ventana principal sin carátulas (servidores, aplicaciones como botones, estado, menú, Desconectar).
4. **R4**: carátulas (`bitmap.image`), preferencias rápidas y rejilla adaptable.
5. GadTools después, aparte (sin motor de distribución; documento propio).

## 8. Lo que necesito que decidas

1. ¿Empiezo por R1 (aviso) y R2 (editor), que son lo más seguro, o directamente la ventana principal?
2. Fichas de servidor con tres líneas: ¿botón multilínea, o lista de tres columnas si el botón no admite saltos de línea?
3. ¿El sabor ReAction debe ser **igual** que el MUI desde el principio, o se admite una primera versión más sencilla (lista fija en vez de rejilla que se adapta)?
4. ¿El sabor ReAction reemplaza a MUI como predeterminado cuando esté, o MUI sigue siendo `auto` y ReAction se elige a mano? (Por ahora MUI.)

## 9. Estado en la 0.1.194: ventana principal

Decisiones tomadas (el usuario pidió «la principal, con las mismas funciones y lo más parecida posible a la de MUI; MUI sigue por defecto»):

- **Prioridad -10** en `GetInfo` (MUI = 0): con `module.gui = auto` gana MUI. Para probar este sabor hay que poner `module.gui = reaction` (ya sale en las sugerencias de la página Interfaz).
- **Sin editor de preferencias todavía**: `MLG_EditPrefsTagList` devuelve `MLERR_UNSUPPORTED`; el botón Preferencias del sabor ReAction llega al programa, que lo cuenta en la línea de estado («El editor de preferencias dio un error»). Hasta el paso R2, las preferencias se cambian volviendo a `module.gui = mui` o con `Moonlight SET`. `MLG_MessageTagList` sí está (desde la 0.1.222 con `requester.class` de ReAction; sin la clase, `EasyRequest` de Intuition).
- **Bibliotecas** (`OpenLibrary`, versión mínima 44): `window.class`, `gadgets/layout.gadget` (con `page.gadget`), `gadgets/button.gadget`, `string.gadget`, `integer.gadget`, `chooser.gadget`, `virtual.gadget` e `images/label.image`. Si falta alguna, `MLG_OpenTagList` da `MLERR_NODEVICE`. **Los nombres con carpeta (`gadgets/`, `images/`) hay que confirmarlos en `SYS:Classes` del usuario.**
- **Sin `reaction_macros.h` ni `<proto/button.h>` y compañía**: `ra_glue.c` abre cada clase y llama a su `_GetClass()` (siempre en `-30`; `PAGE_GetClass` en `-60` y `RethinkLayout` en `-48` de `layout.gadget`, según `inline/layout_protos.h`). Los objetos se crean con `NewObjectA` y el truco de argumentos variables de `mui_glue.c`.
- **Fichas multilínea**: cada ficha es un `button.gadget` con `GA_ToggleSelect` y, como imagen (`GA_Image`), un `label.image` con varias líneas (`\n` separa líneas; el primer texto va en negrita con `LABEL_SoftStyle`). Respuesta a la decisión 2 del apartado 8.
- **Lista y rejilla con barras**: dentro de un `virtual.gadget`. Se rehacen sin cerrar la ventana con `LAYOUT_ModifyChild` + `CHILD_ReplaceObject` (el hijo viejo se suelta y el nuevo hereda los tamaños mínimos) y `RethinkLayout()` de la raíz; las vistas son un `page.gadget`.
- **Varias ventanas, un solo puerto** (`WINDOW_SharedPort`): principal, «Servidor» y «Acerca de»; `next_event()` llama a `WM_HANDLEINPUT` en cada una abierta y traduce a los mismos números `ID_*` que `mui_main.c`, así que el bucle de `ra_main_run` es el de MUI.

Diferencias con la ventana MUI (por ahora):

| MUI | ReAction 0.1.194 |
|---|---|
| carátula de cada aplicación (Guigfx.mcc, escalada) | desde la 0.1.197 `bitmap.image` con `IA_Scalable` 72x96 (se estira, no conserva la proporción); sin PNG, solo el nombre |
| ficha de aplicación elegida en negrita | solo hundida (cambiar el texto de una imagen obliga a rehacer la ficha) |
| rejilla que se adapta al ancho (mínimo 3 por fila) | **3 por fila fijas** |
| barra Balance entre servidores y aplicaciones | `CHILD_WeightBar` (la barra de peso del propio grupo) |
| ventana reabierta en su posición | igual (`WA_Left`/`WA_Top`) |

Dudas que solo se resuelven probando: (1) si `button.gadget` suelta el `label.image` de `GA_Image` al soltarse (si no lo hace, cada refresco pierde unos cientos de bytes por ficha); (2) si `LABEL_Text` copia el texto (el plugin guarda los textos en búferes propios por si no); (3) el aspecto y tamaño mínimo de la rejilla (`SRV_MIN_*`/`APP_MIN_*` de `ra_main.c`); (4) `WA_IDCMP` y los atajos de teclado de los botones; (5) que `layout.gadget` 47 admite `CHILD_ReplaceObject` con `LAYOUT_ModifyChild` en `OM_SET`.

**0.1.197:** fichas de tamaño mínimo fijo (`CARD_W`, `CARD_H`, `SRV_CARD_H` en `ra_main.c`) y carátulas. Clase nueva: `images/bitmap.image`.


## 0.1.208: pestañas del editor y rejilla fija

- **Pestañas** (`clicktab.gadget` con el `page.gadget` dentro): se hacen como el ejemplo oficial `NDK3.2/Examples/Page.c`: `CLICKTAB_Labels` con una lista de nodos, `CLICKTAB_PageGroup`, `GA_RelVerify` y `LAYOUT_DeferLayout`. Los nodos se piden con `AllocClickTabNodeA` y se sueltan con `FreeClickTabNode`; las posiciones salen de `NDK3.2/FD/clicktab_lib.fd` (bias 30: `CLICKTAB_GetClass` -30, `AllocClickTabNodeA` -36, `FreeClickTabNode` -42, `SetClickTabNodeAttrsA` -48, `GetClickTabNodeAttrsA` -54). Antes se había dicho que el orden «no está en el NDK»: sí está, en `FD/` y `SFD/`; también `clib/clicktab_protos.h` y los ejemplos `ClickTab.c`, `Page.c` y `Tabs.c`.
- **Rejilla de aplicaciones**: vuelve a ser fija, 3 fichas por fila, como el mínimo de la de MUI; se quitó el ajuste al ancho (`regrid`, `WMHI_NEWSIZE`), que se había probado en la 0.1.198 a 0.1.204.
- **Reparto servidores / aplicaciones**: servidores arranca al mínimo (pesos 1 y 99, con `CHILD_MinWidth`), como en MUI; la barra de peso sigue siendo `CHILD_WeightBar`.
