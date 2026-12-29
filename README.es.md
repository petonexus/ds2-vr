# Death Stranding 2 VR

[English](README.md) · [Português do Brasil](README.pt-BR.md) · **Español** · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

[Hoja de ruta](docs/ROADMAP.es.md) · [Versiones de Player](https://github.com/petonexus/ds2-vr-releases/releases) · [Controles](docs/LIVE.md) · [Cómo contribuir](CONTRIBUTING.md)

Mod gratuito y no oficial de realidad virtual para la versión de Steam de *Death Stranding 2: On the Beach* en Windows. Camina en primera persona, recoge carga con los mandos de movimiento, consulta la pantalla de tu muñeca y conduce con las manos.

**R47** es una versión alfa centrada en las pruebas de compatibilidad. Este repositorio contiene el mod para Windows, los dos lanzadores, las pruebas y las herramientas de compilación. Los [paquetes de Player](https://github.com/petonexus/ds2-vr-releases/releases) se publican en otro repositorio.

> [!IMPORTANT]
> El mod usa tus partidas guardadas habituales. Haz una copia de seguridad antes de jugar. En algunas escenas el texto de las opciones puede quedar recortado y solo se ve el icono de la cruceta, incluso en el modo **Window**. Evita confirmar una opción que no puedas leer.

## Quiero jugar

1. Consulta la [guía de Player](https://github.com/petonexus/ds2-vr-releases#install-and-play) y las [notas de la versión](https://github.com/petonexus/ds2-vr-releases/releases). Cuando el paquete esté disponible, busca en **Assets** el ZIP de Player que contiene `DS2 VR Player.exe` y `README.txt`. Los archivos **Source code** que genera GitHub son para desarrolladores.
2. Cierra el juego, comprueba tu cuenta de Steam, espera a que termine la sincronización y [haz una copia de tus partidas](docs/SAVES.md). Compara el SHA-256 del ZIP con el de las notas de la versión. Extrae el ZIP fuera de la carpeta del juego y sigue las instrucciones de `README.txt` para instalar o quitar el mod.
3. Conecta el visor OpenXR y los mandos. Si tienes una GeForce, empieza con el perfil **Balanced**. Para reducir la resolución, elige **Light**. Deja desactivada la generación externa de fotogramas. En el visor, selecciona **Settings → Recenter**. Si sientes molestias, deja de jugar.

Player, el lanzador Dev y el panel de VR tienen la interfaz en inglés y en portugués de Brasil. Si Windows está en portugués, usan el portugués de Brasil. En los demás casos, incluso si falla la detección, usan el inglés. Tu elección guardada tiene prioridad. Puedes cambiar el idioma en la parte superior del lanzador o en **Settings → Comfort → Language** en el visor.

### Qué se ha probado

Con una compilación anterior de R47 (`aa9eb66`) se jugó cerca de una hora con el visor. La sesión incluyó una entrega, un combate, el uso del mapa y un guardado manual. Consulta las notas de la versión para saber qué se probó con el paquete que descargues. Aún falta validar la campaña completa.

| Componente | Configuración de referencia |
| --- | --- |
| Juego | Steam `1.10.89.0` en Windows 11, Direct3D 12 |
| PC | Core i5-13400F, 64 GB de RAM, RTX 4080 SUPER de 16 GB |
| VR | Quest 3 a 90 Hz, Virtual Desktop OpenXR (VDXR) y mandos Touch |
| Imagen | Native Framegen, principalmente en Balanced, hasta 1792 × 2016 por ojo |

**Aún no se han confirmado los requisitos mínimos de GPU y VRAM.** Faltan pruebas con la RTX 5070 y otras configuraciones. La compatibilidad con Radeon usa AMD FSR y es experimental. Las tarjetas gráficas Intel aún no son compatibles.

### Controles y problemas conocidos

- A pie, pulsa **Menu** en el mando izquierdo para abrir el panel de VR. Mantén pulsado el botón para abrir el menú del juego. Si ya estás en un menú del juego, mantén pulsado **Menu** durante un segundo para abrir el panel de VR.
- **¿El menú no responde a la palanca?** Deja que la palanca izquierda vuelva al centro, mantén la mano izquierda junto a la oreja izquierda y vuelve a mover esa palanca. Funcionará como una cruceta. No hace falta pulsar **Grip**. En los menús también puedes hacerlo con la mano y la palanca derechas junto a la oreja derecha.
- **¿Solo ves el icono de la cruceta?** Indica qué versión usas y si al mirar al frente o acercar la mano a la oreja cambia la parte visible del texto. Evita revelar detalles de la historia.
- La imagen puede quedar recortada desde ciertos ángulos y el agua puede verse más oscura en un ojo. El perfil **Performance** usa el modo experimental **One Eye** y puede producir defectos de imagen en movimiento.

En Player, abre **How to play** para buscar gestos. Consulta también la [lista de problemas conocidos](https://github.com/petonexus/ds2-vr-releases#known-issues).

## Quiero colaborar

| Objetivo | Por dónde empezar |
| --- | --- |
| Conocer los planes para la versión 1.0 | [Hoja de ruta](docs/ROADMAP.es.md) con las pruebas de la campaña, el rendimiento y los nuevos gestos |
| Compartir el resultado de una prueba, incluso si todo funcionó | [Informe de compatibilidad](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) |
| Informar de un problema o proponer una mejora | Revisa los [temas existentes](https://github.com/petonexus/ds2-vr/issues) y la [guía de contribución](CONTRIBUTING.md). Usa el modelo para [errores](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) o [ideas](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md). |
| Entender los controles | [Tabla que usa el panel de VR](docs/LIVE.md) |
| Hacer pruebas sin el juego ni el visor | [Pruebas independientes](README.md#build-and-test) de visión, manos y movimiento |
| Compilar el mod o Player | [Guía de desarrollo para Windows](docs/BUILD.md) |
| Localizar el código que hay que modificar | [Organización por capas](src/README.md) |
| Hacer una primera contribución o usar un agente de programación | [Flujo de desarrollo](docs/DEVELOPMENT.md), [AGENTS.md](AGENTS.md) y [cuatro skills opcionales](docs/DEVELOPMENT.md#optional-skills) |

Escribe en inglés e indica las versiones del juego y del mod, la GPU, lo que intentaste hacer y lo que ocurrió. Si el problema es de imagen, incluye el visor, el entorno de ejecución de OpenXR, la frecuencia real en Hz, el modo de generación de fotogramas, la escala de renderizado y el ojo afectado. Evita los spoilers. Mantén en privado tus partidas guardadas, grabaciones, datos personales y archivos ZIP de diagnóstico.

## Autoría y licencia

Marco ([petonexus](https://github.com/petonexus)) mantiene el proyecto. El filtro que suaviza el movimiento de las manos, el giro por pasos y las pruebas correspondientes se basan en su trabajo anterior en Trails VR.

La licencia predeterminada del proyecto es [GPL-3.0-or-later](LICENSE). Algunos archivos tienen avisos específicos, como `GPL-3.0-only`. Consulta las cabeceras de los archivos y los [créditos de terceros](THIRD_PARTY.md).

Lee el [acuerdo de licencia del juego](https://store.steampowered.com/eula/3280350_eula_0) antes de usar el mod o colaborar en su desarrollo. Este proyecto independiente de aficionados no tiene relación con Kojima Productions, Sony Interactive Entertainment ni Nixxes. Todas las marcas pertenecen a sus respectivos titulares.
