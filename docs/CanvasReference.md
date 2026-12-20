# Canvas API Reference

The reference for the Canvas public API, one page per public header. Each header page lists the header's interfaces, each on its own page, and describes its free functions. The specs, such as the [CanvasCore spec](../src/CanvasCore/README.md), describe the concepts the API works with, and the reference pages link to them rather than repeating them.

## Headers

| Header                                        | Reference                              | Description                                                    |
|-----------------------------------------------|----------------------------------------|----------------------------------------------------------------|
| [`CanvasCore.h`](../src/Inc/CanvasCore.h)     | [CanvasCore](CanvasCore/CanvasCore.md) | Worlds, the scene graph, assets, animation, UI graphs, logging |

## Conventions

- **Interfaces.** A name that begins with `X` is a [GEM interface](../src/CanvasCore/README.md#gem-interface-model). Canvas implements its interfaces, except the ones an app implements, such as the `XLogger` it passes to `CreateEngine`, and an `XGfxBackend` it may pass there in place of a loaded one. The app receives what an object reports as [events](Events.md), through the [`XEventHandler`](CanvasCore/XEventHandler.md) objects it adds to the object.
- **Results.** A method that can fail returns a `Gem::Result`. Each page lists the results a method returns besides `Gem::Result::Success`.
- **References.** A method that **holds** an object keeps a reference to it. A method that returns a **weak pointer** returns an object without adding a reference, and the pointer is valid while something holds the object. A method that returns an object through an `X**` parameter adds a reference, which the caller releases.
- **Matrices.** Matrices use row vectors, as described in the [root README](../README.md).
- **Threads.** Each header page names the thread rules its interfaces follow.
