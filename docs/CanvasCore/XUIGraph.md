# XUIGraph

A tree of [UI nodes](XUINode.md) and the [UI elements](XUIElement.md) bound to them, drawn in screen space over a [world](XWorld.md), such as a HUD or a menu, or on its own, such as a console. The graph holds its root node, and each node holds its children. [CanvasUI](../CanvasUI.md) describes how UI graphs, nodes, and elements fit together.

Inherits [`XObject`](XObject.md). A world's UI graphs are created by [`XWorld::CreateUIGraph`](XWorld.md#createuigraph-removeuigraph), which the world updates and draws; a UI graph shown on its own is created by [`XEngine::CreateUIGraph`](XEngine.md#createuigraph), which the app updates and draws.

## Nodes

### GetRootNode

```cpp
XUINode *GetRootNode();
```

Returns a weak pointer to the graph's root node, named `UIRoot`, at position (0, 0).

### CreateNode

```cpp
Gem::Result CreateNode(XUINode *pParent, XUINode **ppNode);
```

Creates a node named `UINode` at position (0, 0), and makes it the last child of `pParent`, or of the root node when `pParent` is `nullptr`. `*ppNode` receives the node.

| Result        | When                                |
|---------------|-------------------------------------|
| `BadPointer`  | `ppNode` is `nullptr`               |
| `OutOfMemory` | The node cannot be created or added |

### RemoveElement

```cpp
Gem::Result RemoveElement(XUIElement *pElement);
```

Unbinds `pElement` from its node, as [`XUIElement::Detach`](XUIElement.md#detach) does.

| Result       | When                     |
|--------------|--------------------------|
| `BadPointer` | `pElement` is `nullptr`  |

## Frame

### Update

```cpp
Gem::Result Update();
```

Calls [`XUIElement::Update`](XUIElement.md#update) on each visible element of the graph, each node's elements in binding order, a node's before its children's, and the children in order, and releases each node's expired [handlers](../Events.md#handlers). Stops at the first element whose `Update` fails, and returns that element's result.

| Result        | When |
|---------------|------|
| `WrongThread` | `Update` is called from a thread other than the UI graph's [callback thread](../../src/CanvasCore/README.md#callback-threads): the world's callback thread for a world's UI graph, and otherwise the thread that created it; it changes nothing |

### SubmitRenderables

```cpp
Gem::Result SubmitRenderables(XGfxRenderQueue *pRenderQueue);
```

Submits each node of the graph that has a visible element with content to `pRenderQueue`, which draws the node's elements over what the queue has drawn before. Nodes are submitted a node before its children, and the children in order, so a later sibling and its subtree draw over an earlier sibling and its subtree.

| Result        | When                                    |
|---------------|-----------------------------------------|
| `BadPointer`  | `pRenderQueue` is `nullptr`             |
| `OutOfMemory` | The render queue cannot store a node    |

### GetDevice

```cpp
XGfxDevice *GetDevice();
```

Returns a weak pointer to the graphics device the graph renders with.
