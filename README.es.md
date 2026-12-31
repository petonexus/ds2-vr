# ![Death Stranding 2 VR](docs/images/header.svg)

[English](README.md) · [Português](README.pt-BR.md) · **Español** · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

**Alpha 4**　Mod de VR gratuito y no oficial para *Death Stranding 2: On the Beach* en Steam. Lleva carga con las dos manos, consulta tu muñeca y conduce en primera persona.

Alpha 4 añade la inserción física opcional del cargador y mejora el regreso al modo estéreo. La recarga asistida sigue disponible. Esta versión aún necesita pruebas con un visor físico.

Abre [Controls](docs/LIVE.md#customize-the-controllers) en el Player para personalizar 13 funciones. Meta Quest es el perfil predeterminado y Valve Index es experimental. Puedes deshacer cambios, restablecer cada perfil desde el PC y compartir configuraciones en JSON. Las nuevas asignaciones aún requieren pruebas con visores reales.

En el Player, abre **Home → Headset and controllers → Menu button** para intercambiar la función de Menu con la pulsación del stick izquierdo (L3) o derecho (R3). Guarda y reinicia el juego. El botón Menu del mando izquierdo sigue siendo la opción predeterminada.

En el visor, abre **Settings → Experimental → Ladder placement** para probar **Stabilized** o **Head aiming**. **Immersive** sigue siendo el modo predeterminado. Esta opción solo cambia la colocación de las escaleras.

El contador de FPS es más pequeño y está más cerca del centro. El mod reutiliza texturas y comprueba si hay nuevas lecturas de texto antes de reencuadrar las opciones de diálogo. Seguimos investigando los tirones cerca de grupos de EV y en las carreteras elevadas.

**VR Controller Compatibility** viene activada por defecto en las versiones posteriores a la Alpha 2.4. Si los mandos vibran pero el menú no responde después de cerrar la guía con **B**, comprueba que la opción esté activada en **Home → Headset and controllers** del Player. Si la cambias, guarda los ajustes y vuelve a abrir el juego.

Mira tu muñeca izquierda para probar el tutorial de la rueda de equipo. Abre **Menu → Guide** para saltarlo o repetirlo.

**[▶ Ver el tráiler del mod de VR en YouTube](https://youtu.be/k7Zs30qusLo)**

**Nuestra prioridad es la inmersión en primera persona.** El [objetivo para la versión 1.0](docs/ROADMAP.es.md) es que puedas completar la campaña con comodidad usando solo los dos mandos de VR, combinando gestos, botones y palancas.

El soporte específico para **mandos convencionales (gamepads)** depende de que alguien de la comunidad lo implemente. Si te interesa, puedes [proponer un esquema de control](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) y [enviar el código en un pull request para su revisión](CONTRIBUTING.md#gamepad-support).

[FPS en el visor](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#fps-en-vr) · [Leer las opciones](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#leer-las-opciones) · [Actualizar Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#desinstalar-o-actualizar)

## Elige por dónde empezar

| Quiero… | Empieza aquí |
| --- | --- |
| <img src="docs/images/play.svg" width="24" height="24" align="center" alt="">&nbsp;**Jugar** | [Guía de Player](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#instalar-y-jugar) · [Versiones](https://github.com/petonexus/ds2-vr-releases/releases) · [Controles](docs/LIVE.md) |
| <img src="docs/images/roadmap.svg" width="24" height="24" align="center" alt="">&nbsp;**Explorar** | [Hoja de ruta hacia la versión 1.0](docs/ROADMAP.es.md) · [Problemas conocidos](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#problemas-conocidos) |
| <img src="docs/images/test.svg" width="24" height="24" align="center" alt="">&nbsp;**Probar** | [Playtest DS2 VR](docs/TESTING.md) · [`$ds2-vr-test`](.agents/skills/ds2-vr-test/SKILL.md) · [Informe de compatibilidad](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md) · También nos sirve saber qué funcionó. |
| <img src="docs/images/feedback.svg" width="24" height="24" align="center" alt="">&nbsp;**Opinar** | [Buscar incidencias](https://github.com/petonexus/ds2-vr/issues) · [Informar de un error](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) · [Proponer una mejora](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md) |
| <img src="docs/images/build.svg" width="24" height="24" align="center" alt="">&nbsp;**Colaborar** | [Primeros pasos](docs/DEVELOPMENT.md) · [Compilar y probar](#compilar-y-probar) · [Skills](docs/DEVELOPMENT.md#optional-skills) |

> [!IMPORTANT]
> [Haz una copia de tus partidas](docs/SAVES.md) antes de jugar. Algunas escenas recortan el texto de las opciones. Evita confirmar una opción que no puedas leer.

> [!WARNING]
> **VRAM para la Alpha 2** · Recomendamos **16 GB o más**. Incluso con 16 GB puede haber fallos gráficos, parpadeos y tirones. Si tienes **12 GB o más, pero menos de 16 GB**, empieza con [Ultra Performance](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#ultra-performance) en **Low**. De **10 GB a menos de 12 GB**, usa ese mismo ajuste solo para pruebas experimentales. Por debajo de 10 GB no se ha verificado el funcionamiento y desaconsejamos jugar.
>
> En una prueba breve de VR a **72 Hz** con una **RTX 4080 SUPER de 16 GB** y los ocho grupos en **Low**, el uso de VRAM de toda la tarjeta fue de **8,07 GiB de media** y llegó a **8,31 GiB**. Ese pico puede superarse. La prueba no demuestra que una tarjeta de 8 GB sea suficiente.
>
> Empieza con todo en **Low** y [sube un solo grupo cada vez](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#ajustar-la-imagen), solo si el juego va fluido.
>
> Si usas una tarjeta de 10 o 12 GB, [cuéntanos cómo te fue](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md). También nos sirve saber qué funcionó.

<details>
<summary><strong>Compatibilidad, equipo e idiomas</strong></summary>

- Una versión anterior de R47 (`aa9eb66`) se probó durante cerca de una hora con el visor. Aún falta validar la campaña completa y determinar los requisitos mínimos de GPU.
- **Equipo de la versión anterior de R47.** Steam `1.10.89.0`, Windows 11, RTX 4080 SUPER de 16 GB, Quest 3 a 90 Hz, VDXR y mandos Touch. El soporte para Radeon es experimental. Las GPU Intel aún no son compatibles.
- Con la misma GPU y el perfil Ultra Performance hicimos [dos pruebas breves de la Alpha 2 a 72 Hz](https://github.com/petonexus/ds2-vr-releases/blob/main/README.es.md#equipo-de-prueba).
- **Player y panel de VR.** Inglés y portugués de Brasil. Consulta las notas de la versión que vayas a instalar.

</details>

## Compilar y probar

Ejecuta los ocho grupos de pruebas independientes desde la raíz del repositorio con CMake 3.20 o posterior y un compilador C++20. No necesitas el juego, un visor ni OpenXR.

```sh
cmake -S cmake/core-only -B out/core -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/core --config Release
ctest --test-dir out/core -C Release --output-on-failure --no-tests=error
```

[Documentación](docs/README.es.md) · [Compilación en Windows](docs/BUILD.md) · [Mapa del código](docs/BUILD.md#source-map) · [Guía de contribución](CONTRIBUTING.md)

---

[**Petonexus**](https://github.com/petonexus) · [GPL-3.0-or-later](LICENSE) · [Créditos de terceros](THIRD_PARTY.md) · [Licencia del juego](https://store.steampowered.com/eula/3280350_eula_0)
