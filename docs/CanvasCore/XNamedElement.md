# XNamedElement

An object with a name. Several objects may share a name. Logs name objects by it, and [`XSceneNode::FindChild`](XSceneNode.md#findchild) and [`XWorldObject::FindNode`](XWorldObject.md#findnode) find scene nodes by it. A [world object](XWorldObject.md)'s [unique name](../../src/CanvasCore/README.md#worlds-and-world-objects), which its world finds it by, is separate from its name.

Inherits `Gem::XGeneric`. Every [`XCanvasElement`](XCanvasElement.md) is an `XNamedElement`.

## Methods

### GetName, SetName

```cpp
const char *GetName();
void SetName(const char *szName);
```

`GetName` returns the object's name, or `nullptr` when it has none. The string is valid until the name changes or the object is destroyed. `SetName` copies `szName` as the object's name. An object created with no name has none.
