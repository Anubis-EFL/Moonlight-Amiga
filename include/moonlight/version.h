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
 * moonlight/version.h - numero de version del proyecto Moonlight-Amiga.
 *
 * UNICO sitio donde se escribe la version. Todos los binarios (programa,
 * bibliotecas y plugins) la toman de aqui; el fichero VERSION de la raiz y
 * la primera entrada de CHANGELOG.md deben decir lo mismo.
 * Las reglas estan en docs/VERSIONADO.md.
 */
#ifndef MOONLIGHT_VERSION_H
#define MOONLIGHT_VERSION_H

/* Version del proyecto: MAYOR.MENOR.PARCHE (0.1 es 0.1.0). */
#define ML_VERSION_MAJOR 0
#define ML_VERSION_MINOR 3
#define ML_VERSION_PATCH 38

/* La misma version como texto, y la fecha en el formato de AmigaOS (dd.mm.aaaa). */
#define ML_VERSION_STRING "0.3.38"
#define ML_VERSION_DATE "29.11.2026"

/*
 * Version y revision que llevan las bibliotecas y plugins en lib_Version y
 * lib_Revision. AmigaOS solo tiene dos numeros, asi que:
 *   lib_Version  = MAYOR * 100 + MENOR
 *   lib_Revision = PARCHE
 * El proyecto 0.1.2 es la biblioteca 1.2; el proyecto 1.0.0 sera la 100.0.
 */
#define ML_LIB_VERSION (ML_VERSION_MAJOR * 100 + ML_VERSION_MINOR)
#define ML_LIB_REVISION ML_VERSION_PATCH

/*
 * Cadena $VER que lee el comando Version de AmigaOS.
 *   static const char verstag[] = ML_VERSTAG("Moonlight");
 */
#define ML_VERSTAG(name) "$VER: " name " " ML_VERSION_STRING " (" ML_VERSION_DATE ")"

#endif /* MOONLIGHT_VERSION_H */
