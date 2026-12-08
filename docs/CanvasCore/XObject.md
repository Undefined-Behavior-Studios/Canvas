# XObject

An object created by an [engine](XEngine.md), or by a plugin the engine loaded, and registered with it. The engine keeps a registry of its objects, and logs each object still registered when the engine is destroyed as leaked. An object refers to its engine weakly, so an app releases its objects before their engine.

An object has a name, and several objects may share one. Logs name objects by it, and [`XSceneNode::FindChild`](XSceneNode.md#findchild) and [`XWorldObject::FindNode`](XWorldObject.md#findnode) find scene nodes by it. A [world object](XWorldObject.md)'s [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects), which its world finds it by, is separate from its name.

Inherits `Gem::XGeneric`. Every CanvasCore object but `XEngine`, `XLogger`, and `XCanvasPlugin` is an `XObject`.

## Methods

### GetName, SetName

```cpp
const char *GetName();
void SetName(const char *szName);
```

`GetName` returns the object's name, or `nullptr` when it has none. The string is valid until the name changes or the object is destroyed. `SetName` copies `szName` as the object's name, or removes the name when `szName` is `nullptr`. An object created with no name has none.

### GetEngine

```cpp
XEngine *GetEngine();
```

Returns a weak pointer to the engine the object is registered with, or `nullptr` when it is registered with none.

### GetTypeName

```cpp
const char *GetTypeName();
```

Returns the name of the object's interface, such as `"XSceneNode"`, for logs. The string is valid while the program runs.

### Register, Unregister

```cpp
Gem::Result Register(XEngine *pEngine);
Gem::Result Unregister();
```

`Register` unregisters the object from the engine it is registered with, if any, and registers it with `pEngine`. `Unregister` takes the object out of its engine's registry; an object registered with no engine is unchanged. An object unregisters itself when it is destroyed. Each object an engine creates is registered with it already, so an app calls these only to move an object between engines. Each calls [`XEngine::RegisterObject`](XEngine.md#registerobject-unregisterobject) or `UnregisterObject`.

| Result       | When                                                        |
|--------------|-------------------------------------------------------------|
| `BadPointer` | `Register`: `pEngine` is `nullptr`                          |
