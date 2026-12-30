# Death Stranding 2 VR · Rumbo a la versión 1.0

[English](ROADMAP.md) · [Português do Brasil](ROADMAP.pt-BR.md) · **Español** · [简体中文](ROADMAP.zh-CN.md) · [日本語](ROADMAP.ja.md)

← [Resumen del proyecto](../README.es.md) · [Documentación](README.es.md)

**El objetivo de la versión 1.0 es poder completar toda la campaña cómodamente en VR sin tener que recurrir a un mando convencional.** Los botones y las palancas de los mandos de VR forman parte de esa experiencia.

Esta hoja de ruta puede cambiar. A medida que juego, recibo informes de quienes prueban el mod y reviso las contribuciones, puedo añadir funciones, revisar prioridades y cambiar el orden del trabajo. Las etapas reflejan el plan actual. Aún no hay fechas de lanzamiento fijas.

## Ahora · Alfa

Con una compilación anterior de R47 se jugó cerca de una hora con el visor. Alpha 3.1 es la base de código de este trabajo (`1de5609`). Los cambios reunidos en esta rama siguen en pruebas y necesitan validación con el visor. No se ha anunciado ningún lanzamiento de esta rama.

| Prioridad | Próxima prueba | Cómo saber si funciona |
| --- | --- | --- |
| Leer las opciones y elegir una | Comprobar que la escena completa se muestre tanto de forma automática como al acercar la mano a la oreja. | El texto se lee con ambos ojos. Cada pulsación selecciona una sola opción y se recupera la vista anterior. No se selecciona nada con solo levantar la mano. |
| Investigar las caídas de rendimiento cerca de grupos numerosos de enemigos voladores (BT en inglés) | Repetir el recorrido con la versión actual. Comparar el rendimiento antes, durante y después del encuentro y repetir la prueba sin el mod. | Conocemos la causa y podemos repetir el recorrido con el visor sin pausas prolongadas. |
| Iniciar y terminar una sesión | Instalar el mod, cargar una partida, guardar, salir, reanudar la partida y quitar el mod. | El juego y la sesión de VR se cierran correctamente. Se puede retomar la partida con el mod o sin él. |

### Qué sabemos de la caída de rendimiento

En una prueba anterior con R34, el juego pasó de unos 30 a 8 pares de imágenes estereoscópicas reales por segundo durante casi dos minutos. Hubo pausas de hasta 170 ms. Se registró otra caída similar sin ningún grupo a la vista. La causa sigue sin conocerse. Compararemos el tiempo por fotograma y, en VR, contaremos por separado los pares originales, los fotogramas generados y los fotogramas enviados a OpenXR.

## A continuación · Comodidad y continuidad

- **Imagen y cámara.** Investigar por qué el agua se ve más oscura en un ojo, algunas luces siguen los movimientos de la cabeza y ciertos cambios de cámara desorientan. Comparar el mismo tramo en los dos modos de escena.
- **Controles.** Pasar de una terminal al mapa, volver a la vista en primera persona, entrar y salir de vehículos y recuperar el control tras una pausa o al volver a cargar una partida. Anotar cualquier acción que requiera otro dispositivo.
- **Compatibilidad.** Comparar el mismo recorrido con distintas GPU, visores y entornos de ejecución de OpenXR. Dar prioridad a la RTX 5070, las tarjetas con menos VRAM y las Radeon. Publicar las configuraciones probadas y los límites observados. Aún no se han determinado los requisitos mínimos.

### Equilibrio al caminar y correr

**Abrir los dos brazos y sujetar las dos correas de la mochila ya son dos formas de estabilizarse.** El gesto de brazos abiertos funciona sin apretar los mandos y puede iniciarse antes del aviso de desequilibrio. Aún hay que probar con el visor si ambos gestos ofrecen una estabilidad equivalente al correr.

Quien prefiera las correas ya puede agarrarlas a la altura del pecho aunque la mochila se mueva al correr. Cada mano vibra al agarrar una correa, sin necesidad de seguir el movimiento de la mochila. Comprobar ambas manos durante una carrera con el visor.

Comparar ambos gestos en el mismo tramo y con la misma carga, caminando y corriendo. Probar cada uno antes de perder el equilibrio y durante el desequilibrio. El balanceo natural de los brazos no debe activar el apoyo, y abrirlos para equilibrarse no debe quitar la mochila.

## En paralelo · Inmersión

### Primero, comprobar el giro opcional de la tabla al inclinar el cuerpo

Una opción de Experimental permite dirigir la tabla inclinando la cabeza y el torso a la vez. Está desactivada inicialmente y tiene prioridad la palanca izquierda. Los gestos para activar el turbo y saltar siguen disponibles.

1. Partir de una posición neutra y cómoda. Comprobar que una ligera inclinación produce un giro suave y que al volver al centro la tabla deja de girar.
2. Mirar alrededor, agacharse para activar el turbo y saltar. Comprobar si se producen giros involuntarios.
3. Comprobar que la palanca tiene prioridad al corregir el rumbo. Comparar tramos rectos, curvas amplias y curvas cerradas, tanto de pie como en posición sentada.

### Después, ajustar los gestos más frecuentes

| Gesto | Resultado deseado |
| --- | --- |
| Consultar el peso en la muñeca | La pantalla de la muñeca ya muestra el peso, la capacidad y los estados de aviso y crítico. Si se supera la capacidad, muestra el exceso en kg cuando hay espacio. Comprobar con el visor la legibilidad en ambos ojos y los umbrales de alerta del juego. |
| Usar la habitación privada | Las acciones estacionarias, como beber, ya pueden mantenerse en primera persona con la mirada libre. Comprobar con el visor la vista y la recuperación de los controles de la habitación. La protección de la cámara debe mantenerse al caminar, cambiar de lugar y entrar en escenas. |
| Apuntar y cambiar de objetivo | Probar un poco más de inercia para sentir el peso del arma. Conservar la rapidez al cambiar de objetivo, la precisión del disparo y la estabilidad al apuntar con ambas manos. |
| Guardar carga | Saber cuándo se puede soltar una caja en la mochila sin estirar demasiado el brazo. Poder dejarla caer o lanzarla sin guardarla por error. |
| Recoger y equipar objetos | Distinguir cuándo un objeto está al alcance de la mano y cuándo se puede equipar el que se sostiene. |
| Recarga manual | La inserción física opcional ya exige alinear el cargador y empujarlo hasta que encaje por completo. El tope y la resistencia son visuales y se comunican mediante la vibración del mando, sin ejercer fuerza física. Comprobar con el visor la alineación y la respuesta de cada arma. Sigue disponible la inserción asistida. |
| Escalar y combatir | Reducir el esfuerzo y las acciones involuntarias al repetir movimientos. Conservar los controles alternativos en los mandos de VR. |

Si un gesto impide avanzar o hace incómoda una acción obligatoria, pasa a ser prioritario para la versión 1.0. Las demás mejoras de inmersión pueden continuar después del lanzamiento.

## Beta · Desde la primera sesión hasta el final de la campaña

Registrar los tramos probados con el visor sin revelar detalles de la historia. Volver a los puntos donde hubo que interrumpir la partida o pedir ayuda. Comprobar también que se pueda cargar una partida, volver a intentarlo tras un fallo y continuar en otra sesión.

### Criterio para publicar la versión 1.0

Completar la campaña principal con el visor y los mandos de VR en una configuración documentada. Confirmar que se puedan leer todas las opciones obligatorias y que ningún problema conocido de controles, imagen, rendimiento o comodidad impida terminar la campaña. Tras las correcciones, repetir los tramos afectados con la versión candidata.

## Cómo colaborar

Usa los modelos para compartir un [resultado de compatibilidad](https://github.com/petonexus/ds2-vr/issues/new?template=compatibility.md), [informar de un error](https://github.com/petonexus/ds2-vr/issues/new?template=bug_report.md) o [proponer una mejora](https://github.com/petonexus/ds2-vr/issues/new?template=proposal.md). También nos ayuda saber cuándo todo funciona. Escribe en inglés e indica la versión, el equipo, la acción y el resultado. Si algún gesto te cansó o necesitaste otro mando, cuéntanos qué intentabas hacer y cómo conseguiste continuar. Evita los spoilers y mantén en privado tus partidas guardadas, grabaciones y datos personales.
