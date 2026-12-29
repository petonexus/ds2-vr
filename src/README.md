# Source layers

Read the [architecture guide](../docs/ARCHITECTURE.md) for layer boundaries.

- Start with [core](core) for tracking math, hand gestures and turning.
- Inspect [xr](xr) and [render](render) for frame timing, headset input and image processing.
- See [decima](decima) for engine integration and [ds2](ds2) for how the game responds.
- Use [loader](loader) for startup and compatibility checks.

For a first change, try the [standalone tests](../README.md#build-and-test). The [Windows guide](../docs/BUILD.md) covers the full build, both launchers and packaging.
