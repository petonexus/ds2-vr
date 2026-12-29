# Death Stranding 2 VR · Documentación

[English](README.md) · [Português](README.pt-BR.md) · **Español** · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

[Proyecto](../README.es.md) · [Hoja de ruta](ROADMAP.es.md) · [Guía de Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md)

**Comprueba la versión.** La guía de Player puede describir una alfa más reciente. Consulta el manual del ZIP que usas y el commit indicado en las notas de esa versión.

## Primera contribución

Prueba el [ejercicio de giro](DEVELOPMENT.md#first-ten-minutes) con CMake y un compilador C++20. No necesitas el juego ni un visor. También puedes ayudar sin compilar, compartiendo una prueba o mejorando una instrucción. Las guías técnicas enlazadas están en inglés.

| Objetivo | Por dónde empezar |
| --- | --- |
| <img src="images/test.svg" width="22" height="22" alt="" align="center"> **Compartir resultados o ideas** | [Compatibilidad](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · [Error](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [Sugerencia](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Localizar el código** | [Mapa del código](BUILD.md#source-map) · [Arquitectura](ARCHITECTURE.md) |
| <img src="images/play.svg" width="22" height="22" alt="" align="center"> **Cambiar un gesto** | [Seguir la entrada en el código](ARCHITECTURE.md#follow-a-gesture) · [Revisar los controles](LIVE.md#control-table) |
| <img src="images/feedback.svg" width="22" height="22" alt="" align="center"> **Editar textos** | [Archivos de la interfaz](ARCHITECTURE.md#interface-text-and-settings) · [Lista de comprobación de Player](../.agents/skills/ds2-vr-player/SKILL.md) · [Revisar guías](DEVELOPMENT.md#documentation-changes) |
| <img src="images/build.svg" width="22" height="22" alt="" align="center"> **Compilar en Windows** | [Preparar el entorno](BUILD.md#full-development-build) · [Elegir una prueba](BUILD.md#choosing-a-check) · [Crear el paquete](BUILD.md#package-the-player) |
| <img src="images/roadmap.svg" width="22" height="22" alt="" align="center"> **Preparar un PR** | [Cómo contribuir](../CONTRIBUTING.md) · [Demostración de la función](../CONTRIBUTING.md#show-the-feature-in-action) · [Skills opcionales](DEVELOPMENT.md#optional-skills) · [Plantilla de PR](../.github/pull_request_template.md) |

## ¿Qué archivos afectan a la compilación o al paquete?

- La [tabla de controles](LIVE.md#editing-the-guide) alimenta el panel de VR y Player. Conserva los nombres de las filas y comprueba la traducción al portugués y las ilustraciones.
- El ZIP incluye las guías en [inglés](player/README.txt) y [portugués](player/LEIA-ME.txt). La [herramienta de empaquetado](../tools/player_package.py) rellena la versión y los valores de verificación. Consulta las [pruebas de ambas guías](../tools/tests/test_player_package.py).
- El [mapa de hooks](hooks/1.10.89.0.md) corresponde a la versión indicada en [game.toml](../game.toml). Una herramienta lee la tabla para comprobar que coincide con el código.

Antes de jugar, [haz una copia de tus partidas](SAVES.md). Al informar de un problema en público, omite los datos personales, los registros, las grabaciones y las partidas guardadas. Para problemas delicados, consulta la [guía de seguridad](../SECURITY.md).
