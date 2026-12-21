# CanvasUI

CanvasUI is the Canvas user interface: the HUDs, menus, and in-game screens of a game, and the panels, lists, trees, and text boxes of a tool. A UI is a **UI graph**, a tree of nodes that CanvasUI lays out, styles, routes input through, and draws with the same graphics device, in the same frame, as the worlds it is shown with. Its public interface is part of `src/Inc/CanvasCore.h`.

CanvasUI is part of the Canvas engine core. [CanvasCore](../src/CanvasCore/README.md) creates UI graphs, holds a world's UI graphs, and loads the graphics backend that draws them. CanvasUI draws its text with [CanvasText](../src/CanvasText/), and takes no dependency on a graphics API: it describes what to draw as [draw lists](#rendering), which the graphics backend draws.

## Concepts

| Concept | Interface | What it is |
|---|---|---|
| **UI graph** | `XUIGraph` | A tree of nodes rendered into a view, such as a world's HUD, a console, or a tool window |
| **Node** | `XUINode` | A rectangle in the graph: it has a layout, a box it draws (background, border, corners), the elements it holds, and its children |
| **Element** | `XUIElement` | Content drawn in a node's box, text (`XUITextElement`) or an image (`XUIImageElement`), or a [control](#controls) |
| **Font** | `XFont` | A font face, read from font data |
| **Style sheet** | `XUIStyleSheet` | Rules that set node properties by class and state |
| **Control** | `XUIButtonElement`, `XUISliderElement`, ... | An element that gives its node interaction, such as a button or a list, and raises control events |
| **Item source** | `XUIItemSource` | An interface the app implements to supply the items of a list or tree |

A UI graph has a **root node**, which fills the graph's bounds, and a **popup root**, whose subtree draws over the root node's subtree and receives input first (see [Popups](#popups)). The graph holds both roots, and each node retains its children and the elements on it. A node is in the UI graph that made it for its whole life.

A node is an [event source](Events.md#event-sources), which raises the [input and control events](#events) of its subtree, and a [behavior host](Behaviors.md#ui-graph-nodes), which holds the game's behavior bindings for it. Elements, controls included, do their own work: a button raises `Clicked` with no handler or behavior on its node. Handlers and behaviors add what the game does with it.

## Hosting

A UI graph is made by `XWorld::EmplaceUIGraph`, which makes it one of the world's UI graphs, or by `XGameSession::EmplaceUIGraph`, which makes it one of the game session's own UI graphs, shown independently of every world. It stays one until `XWorld::RemoveUIGraph` or `XGameSession::RemoveUIGraph` takes it out.

- **World UI graphs** are updated by `XWorld::Update`, after the world's world objects, and drawn over the rendered world, each over the UI graphs added before it. A world's HUD and menus are its UI graphs.
- **Game session UI graphs** are updated by their game session's update, inside `XEngine::Update`, after the active world, and drawn by the app, such as a console drawn over every world, or the panels of a tool window.

A UI graph is rendered into a view, a rectangle of a target surface (see [Rendering](Rendering.md#views)), with `XRenderer::RenderUIGraph`. Its **bounds**, set with `XUIGraph::SetBounds`, are a rectangle in whole pixels of that view, which the root node fills; what lies outside the view's rectangle is clipped. The target is a window's back buffer or a texture, so a UI drawn into a texture can be shown on an object in a world, such as a screen on a wall. A UI shows a world in a view drawn in a node's box, such as an editor's 3D panel, or through an image element whose image is a surface a world is drawn into, such as a minimap.

## Coordinates and Units

Every UI length is in **UI units**. One UI unit is `XUIGraph::GetScale` pixels of the view, so a UI keeps its size on screens of different pixel density when the app sets the scale from the window's density. The origin of a graph is the top-left corner of its bounds, and y increases downward.

A node's **border box** is the rectangle layout gives it. Its **padding box** lies inside its border, and its **content box** lies inside its padding. Each box is in the graph's coordinates, and layout rounds box edges to whole pixels, so lines and text are crisp.

## Nodes

A node has:

- **Children**, in order. `XUINode::EmplaceChildNode` makes a node as the node's last child. `XUINode::Move(pNewParent, pBefore)` moves a node, with its subtree, to a child of `pNewParent`, just before its child `pBefore`, or last when `pBefore` is `nullptr`. A node moves only under a node of its own UI graph, and its graph's root node and popup root do not move. Moving a node into its own subtree fails with `Gem::Result::InvalidArg` and changes nothing. `XUINode::Remove` queues a node for deletion (see [Removal](#removal)).
- **Layout properties**, which [layout](#layout) uses to size and place it and its children.
- **Box properties**: background color, border width and color per edge, corner radius per corner, and opacity, which multiplies the opacity of the node's subtree.
- **Text properties**, which its text elements use and which its descendants inherit (see [Text](#text)).
- **Classes**, names a [style sheet](#style) selects nodes by, such as `"toolbar"` or `"danger"`.
- **States**: hovered, pressed, focused, disabled, selected, checked, and expanded. CanvasUI sets hovered, pressed, and focused from input; the app and [controls](#controls) set the others.
- **Visibility.** A hidden node, with its subtree, takes no space in layout, draws nothing, and receives no input.
- **Clipping.** A node that clips its contents draws its elements and its descendants only inside its padding box. Its own box draws whole.
- **Hit testing.** A node that is not hit-testable is skipped by hit testing, and its children are still tested, so a decorative label over a button lets the button receive the click.
- **Draw order.** A node draws its box, then its elements in the order they were made, then its children in order. A child's **layer**, a signed integer, reorders it among its siblings: siblings draw in increasing layer, and in child order within a layer.

A property set on a node with `XUINode::Set...` is the node's **own value**, which wins over every style sheet. `XUINode::ClearProperty` removes it.

### Removal

`XUINode::Remove` puts a node, with its subtree, in its UI graph's **deletion queue**: any node other than the graph's root node and popup root. A queued node stays in its place, takes no part in layout, is not drawn, hit tested, or given focus, handles no events, and stays queued, and every reference to it stays valid until it is deleted. At the start of its next `XUIGraph::Update`, the UI graph raises `Removed` on each queued node, in the order they were queued, so that every context that refers to it addresses its deletion, then delivers the [behavior callbacks](Behaviors.md#ui-graph-nodes) of the queued nodes' bindings, and deletes the queued nodes, releasing their subtrees. `Removed` names the top of what is deleted, a node with its subtree, and bubbles, so a handler on any ancestor, such as the root node, hears every removal below it. What a handler queues then is deleted by the same update, once nothing more is queued. `XUINode::SetVisible` hides a node that stays.

Using a node after its deletion, or after its UI graph is destroyed, is undefined, as for the contents of a world (see CanvasCore's [Live Objects](../src/CanvasCore/README.md#live-objects)). Destroying a UI graph deletes its nodes, delivering no callbacks.

## Elements

`XUINode::EmplaceUITextElement`, `EmplaceUIImageElement`, and the other element kinds' `Emplace` methods make an element on the node, until `XUINode::RemoveUIElement` takes it off. An element draws in its node's box.

- **Text element** (`XUITextElement`): UTF-8 text, laid out in the node's content box with the node's text properties. An auto-sized node is sized to its text.
- **Image element** (`XUIImageElement`): a surface, or a rectangle of one, drawn in the node's content box with a tint color. Its fit is one of **stretch**, **contain** (the whole image, keeping its aspect ratio), **cover** (fills the box, keeping its aspect ratio, cropped), or **nine-slice**, which keeps the image's four corners at their size, stretches its edges along one axis, and stretches its center, by the slice insets the element gives. An auto-sized node is sized to its image.

  An image element's **fill** draws only part of its image, without scaling it, such as the bar of a health meter or the sweep of a cooldown. The fill is a fraction from 0 to 1, 1 by default, and a direction: left to right, right to left, top to bottom, bottom to top, or radial, clockwise or counterclockwise from a start angle around the image's center. A fill of 0.73 from left to right draws the left 73% of the image where it would draw the whole image. A nine-slice image fills its whole drawn area the same way.

## Layout

Layout gives each node its border box. `XUIGraph::Update` lays out the nodes whose layout properties, text, images, or children changed since the previous update, and the nodes whose boxes depend on them.

**Size.** A node's width and height are each **auto**, a length in UI units, or a percent of its parent's content box, and each is bounded by a minimum and a maximum. An auto size is the size of the node's content: its children's layout, and its text or image.

**Placement.** A node is placed in **flow**, by its parent's layout, or **absolutely**, by offsets from its parent's padding box edges: left, top, right, and bottom. Each offset is a length in UI units or a percent of the parent's padding box along its axis. An absolute node has a **pivot**, a point in its border box given as a fraction of its width and of its height, (0, 0) at its top-left corner by default: the left and top offsets place the pivot, and the right and bottom offsets place it measured from the opposite edges. A crosshair centered on the screen has left and top offsets of 50% and a pivot of (0.5, 0.5), and a minimap in the top-right corner has right and top offsets of 2% and a pivot of (1, 0). An absolute node with both left and right offsets, and no width, stretches between them, and the same holds for top and bottom. An absolute node takes no space in its parent's flow.

**Flow.** A node lays out its flow children in a line along its **direction**, row or column:

| Property | Values | What it does |
|---|---|---|
| Direction | Row, Column | The axis children are placed along |
| Justify | Start, Center, End, SpaceBetween | Where children sit along the axis when there is space left |
| Align | Start, Center, End, Stretch | Where children sit across the axis; Stretch fills the content box across the axis |
| Gap | Length | Space between adjacent children |
| Padding | Length per edge | Space between the border and the content box |
| Margin | Length per edge | Space a child keeps around its border box |
| Grow | Number | A child's share of the space left along the axis |
| Shrink | Number | A child's share of the space taken back when its siblings overflow the axis |

Start and end are the left and right edges along a row, and the top and bottom edges along a column; across the axis, they are the top and bottom edges for a row, and the left and right edges for a column. A child's own **self-align** overrides its parent's align for that child.

## Text

**Fonts.** `XEngine::CreateFont` reads a font face from TrueType font data, the glyph outlines of the `glyf` table. A **font family** is a name and the faces registered under it, each with a weight and whether it is italic. `XUIGraph::SetFontFallback` sets an ordered list of families: a character that the chosen face lacks is drawn from the first family in the list that has it, and a character no family has is drawn as the face's missing-glyph shape.

**Text properties** are font family, size, weight, italic, color, line height (a multiple of the face's line spacing), horizontal alignment (start, center, end), wrap (none, at words, at any character), overflow (visible, clip, or ellipsis), and maximum line count. A node inherits each text property from its parent unless the node has its own value or a style sheet sets it. The root node's text properties are the graph's defaults.

**Layout of text.** Text is laid out as UTF-8 code points. Adjacent glyphs are spaced by the face's advance widths and by its kerning pairs, from its `GPOS` pair adjustments, or from its `kern` table when it has no `GPOS` table. A line break in the text starts a new line; wrapping breaks lines at spaces, or between any two characters for character wrap; ellipsis overflow ends the last line that fits with an ellipsis.

**Glyph rendering.** Glyphs are drawn from glyph atlases. Text at or above the **SDF threshold** size is drawn from signed distance field glyphs, which stay sharp under scaling and rotation, such as text on a UI drawn into a texture in a world. Text below it is drawn from glyphs rasterized at its exact pixel size, which are sharper at small sizes.

**Text positions.** A **text position** is a byte offset into a text element's UTF-8 text, at a code point boundary. A text element answers:

- **Hit test**: the text position nearest a point, and whether the point is over the text.
- **Caret rectangle**: the rectangle of a caret drawn at a text position.
- **Selection rectangles**: the rectangles covering the text between two positions, one per line.
- **Line of a position**, and the start and end positions of a line.

## Style

A **style sheet** (`XUIStyleSheet`) is an ordered list of rules. A rule has a **selector** and the property values it sets. A selector names a control type, a control's part, one or more classes, and one or more states, in any combination, and selects each node that has all of them, such as every `Button` that is hovered, or every node with the class `toolbar`.

`XUIGraph::SetStyleSheet` sets the graph's style sheet. A property of a node resolves to the first of:

1. The node's own value.
2. The value of the last matching rule that sets it.
3. For a text property, the parent node's value.
4. The property's default.

A node whose states change, such as on hover, takes its new values in the same `XUIGraph::Update`. A style sheet is built with `XUIStyleSheet::AddRule`, or read from a style sheet file:

```
Button {
    background-color: #2D2D30;
    corner-radius: 4;
    padding: 4 8;
}
Button:hovered {
    background-color: #3E3E42;
}
.danger:pressed {
    background-color: #B02020;
}
```

A **theme** is a style sheet a tool or game uses for its whole UI, so a creator changes the look of a UI by editing its style sheet, with no change to code.

## Input

The app passes input to a UI graph as **input messages**, CanvasPlatform's [`InputMessage`](../src/CanvasPlatform/README.md#input-messages), with `XUIGraph::SendInput`: pointer moves and leaves, button presses and releases, wheel scrolls, key presses and releases, text input, text composition, and the window's focus. `SendInput` copies each message and its text, and converts its position from the pixels of the graph's view to the graph's UI units, from the top-left corner of its bounds. A window's client-area pixels are the pixels of its back buffer, which are the pixels of a view of the whole back buffer; for another view, the app maps each position into the view's pixels before it sends the message, such as from the window that shows a texture into the texture's view. The graph queues the messages and processes them in order during `XUIGraph::Update`, raising the [input events](#events) each one causes from the node it targets.

**Hit testing.** A pointer message targets the topmost node under the pointer: the last in draw order among the visible, hit-testable nodes whose border box holds the point and whose clipping ancestors' padding boxes hold it too. The popup root's descendants are tested before the root node's subtree, and the popup root itself is passed over.

**Routing.** Input and control events route as the [event system](Events.md#routing) routes every event that bubbles: through the target's ancestors from the root down in the `Preview` phase, to the target, and through its ancestors from the target up in the `Bubble` phase. A handler that sets `Handled` stops the route. The [Events](#events) table gives which event types bubble.

**Default actions.** CanvasUI and controls act on an input event after its route is complete, as the event's **default action**. The nearest control on the route that acts on the event carries it out, and the controls farther up the route leave it, so a button inside a list row clicks and the list leaves the row's item uninvoked. A button clicks on `PointerUp`; a scroll view scrolls on `PointerWheel` when it can scroll in the wheel's direction, so a wheel over nested scroll views scrolls the innermost one that can; `PointerDown` focuses the nearest focusable node on its route; and `Tab` moves focus on `KeyDown`. A handler that sets `Handled` anywhere on the route cancels the default action, so a game overrides a control by handling the input events it acts on, such as a scroll view's `Preview` handler that takes a drag starting on a button. Hover and pointer capture change before the event that causes the change is raised.

**Pointer capture.** A node that captures the pointer, with `XUINode::CapturePointer`, is the target of every pointer message until it releases capture or the button that began the capture is released, such as a slider thumb that follows a drag beyond its track.

**Hover.** The hovered nodes are the target of the last pointer move and its ancestors, and no node after a pointer leave message. A node raises `PointerEnter` and `PointerLeave` when it gains and loses the hovered state.

**Focus.** One node of a graph at most has **keyboard focus**. A focusable node gains focus from a `PointerDown` on it or on a node within it that is not focusable, when the app calls `XUINode::Focus`, or by navigation. Hiding or removing the focused node, or an ancestor of it, clears focus, and the node raises `FocusLost`; releasing it clears focus with no event. Key and text messages target the focused node, or the root node when no node has focus.

- **Tab navigation** moves focus to the next focusable node in tree order, or the previous with Shift. A node's **tab index** places it before the nodes of a higher index; nodes of equal index keep tree order.
- **Directional navigation**, by arrow keys, moves focus to the nearest focusable node in that direction, measured between border box centers.

**Window focus.** A window that loses focus receives no release for the buttons and keys still held, so a focus-lost message releases pointer capture and ends the pressed state. The graph keeps its focused node while the window lacks focus: the node raises `FocusLost` when the window loses focus and `FocusGained` when the window gains it again.

**Text composition.** An input method that composes text, such as one that builds a character from several keystrokes, sends composition messages with the text being composed. The focused text box shows that text at its caret, and the app places the input method's candidate window with `XWindow::SetCompositionRect`, at the rectangle `XUIGraph::GetCompositionRect` returns in pixels of the view the graph renders into, which are the window's client-area pixels for a view of the whole back buffer; for another view, the app maps the rectangle into the window that shows it.

## Events

Canvas registers CanvasUI's event types when the engine is created, and nodes raise them as [events](Events.md). Each is declared in `CanvasCore.h` as a struct, such as `Canvas::PointerDownEvent`, for `Canvas::AddHandler`.

**Input events.** A node raises these as it processes the [input messages](#input) that target it:

| Event type | Bubbles | Arguments | Raised when |
|---|---|---|---|
| `PointerMove` | Yes | `Position`, modifiers | The pointer moves over the node, or while the node captures the pointer |
| `PointerDown`, `PointerUp` | Yes | `Position`, `Button`, modifiers | A pointer button is pressed or released over the node, or while the node captures the pointer |
| `PointerWheel` | Yes | `Position`, `Delta`, modifiers | The wheel turns over the node, or while the node captures the pointer |
| `PointerEnter`, `PointerLeave` | No | | The node gains or loses the hovered state |
| `KeyDown` | Yes | `Key`, `Repeat`, modifiers | A key is pressed, or repeats, while the node has focus |
| `KeyUp` | Yes | `Key`, modifiers | A key is released while the node has focus |
| `TextInput` | Yes | `Text` | Text is typed while the node has focus |
| `Composition` | Yes | `Text`, `Caret` | An input method changes the text it composes while the node has focus; `Text` is empty when composition ends |
| `FocusGained`, `FocusLost` | No | | The node gains or loses keyboard focus, or the window gains or loses focus while the node has keyboard focus |

| Argument | Value type | Value |
|---|---|---|
| `Position` | `Vector2` | The pointer, in the graph's UI units |
| `Button` | `Enum` | `Left`, `Right`, `Middle`, `X1`, or `X2`, as CanvasPlatform's `MouseButton` names them |
| `Delta` | `Vector2` | Wheel notches, x to the right and y away from the user |
| `Key` | `Enum` | A physical key, as CanvasPlatform's `Key` names it, such as `A`, `Enter`, or `LeftShift` |
| `Repeat` | `Bool` | Whether the key is repeating while held |
| `Text` | `String` | UTF-8 text |
| `Caret` | `Int` | The caret's byte offset in the composed text |
| Modifiers: `Shift`, `Ctrl`, `Alt` | `Bool` | Whether either key of the modifier is held |

**Lifecycle events.** A node raises this as its UI graph deletes it:

| Event type | Bubbles | Arguments | Raised when |
|---|---|---|---|
| `Removed` | Yes | | The node, queued by `XUINode::Remove`, is about to be deleted, at the start of its UI graph's update (see [Removal](#removal)) |

**Control events.** A control raises its events from its node, and they bubble. The [Controls](#controls) table lists each control's events.

## Controls

A **control** is an element that gives its node interaction. Canvas carries out the interaction: as the [default actions](#input) of the input events that reach its node, a control sets its node's states and raises **control events**. A node makes a control with the control's `XUINode::EmplaceUI<Kind>Element`, like any element, and a style sheet selects the node by the control's type name, such as `Button`.

A control's content is its node's other elements and box. A button's label is a text element or an image element of the button's node, a button with an icon beside its label has a child node for each, and its background is the node's box, which a style sheet changes with the node's hovered and pressed states:

```
Button { background-color: #2D2D30; padding: 4 8; }
Button:pressed { background-color: #1E1E1E; }
```

A control that draws more than its node's box and elements draws its **parts** itself, such as a slider's track and thumb. A part is a box the control places within its node: it has the box properties of a node and draws with the same [draw list](#rendering) primitive as a node's box, and a style sheet sets its properties by the control's type name and the part's name, such as `Slider::thumb`, with the node's states, such as `Slider:hovered::thumb`.

| Control | Interface | What it does | Parts | Control events (arguments) |
|---|---|---|---|---|
| `Button` | `XUIButtonElement` | Clicks when the pointer is pressed and released over its node, or when its node has focus and Enter or Space is pressed | | `Clicked` |
| `CheckBox` | `XUICheckBoxElement` | Toggles its node's checked state when clicked, and draws its box before its node's other elements | `box`, `check` | `Toggled` (`Checked`: `Bool`) |
| `Slider` | `XUISliderElement` | Holds a value between a minimum and a maximum, set by dragging its thumb along its track, by clicking the track, or by arrow keys | `track`, `fill`, `thumb` | `ValueChanged` (`Value`: `Float`) |
| `ScrollView` | `XUIScrollViewElement` | Scrolls its node's children within its node's padding box, which clips them, by the wheel, by dragging its scroll bars, and by keyboard navigation | `scrollbar`, `scrollthumb` | `Scrolled` (`Offset`: `Vector2`, in UI units) |
| `TextBox` | `XUITextBoxElement` | Edits the text of its node's text element, on one line or many, with a caret, selection, clipboard copy, cut, and paste, and undo of its edits | `caret`, `selection` | `TextChanged`, `Submitted` |
| `List` | `XUIListElement` | Shows the items of an [item source](#item-sources) as a scrolled column of row nodes, its node's children, with single or multiple selection | | `SelectionChanged`, `ItemInvoked` (`Item`: `Int64`) |
| `Tree` | `XUITreeElement` | A list whose items have children, shown when their item is expanded | `expander` | `SelectionChanged`, `ItemInvoked`, `Expanded`, `Collapsed` (each `Item`: `Int64`) |

`TextChanged` and `Submitted` carry no arguments: a handler reads the text from the text box's text element. `SelectionChanged` carries none either: a handler reads the selection from the list or tree.

A control event bubbles from the control's node, so a handler on an ancestor receives the events of every control beneath it, such as a panel handling the clicks of all its buttons. A [behavior](Behaviors.md) bound to a node is another way to answer its controls' events, such as a `VolumeSlider` binding that sets the game's volume from a slider's `ValueChanged`.

The app makes its own controls from nodes it builds, by adding handlers for the input events they act on, such as a color picker built from image elements, or as a behavior type, which content may then bind to nodes. A node with the class of the app's control type is styled like any other.

## Item Sources

A list or tree shows the items of an `XUIItemSource`, a GEM interface the app implements and the control holds by reference count. An item is identified by a 64-bit **item id** the source chooses.

| Method | Returns |
|---|---|
| `GetItemCount(parent)` | The number of children of `parent`, or of the top level when `parent` is the null item, id 0, which no item has |
| `GetItem(parent, index)` | The id of a child |
| `HasChildren(item)` | Whether a tree shows an expander for the item |
| `BindRow(item, row)` | Fills a row node with the item's content, such as setting a text element's text |

A list creates rows only for the items in view, plus a few beyond each edge, and reuses a row for another item as the view scrolls, so a list of a hundred thousand items costs no more than a list of the rows it shows. Every row of a list or tree has the control's row height. The app calls `XUIListElement::InvalidateItems` when the source's items change, and the list reads them again in the next `XUIGraph::Update`.

## Popups

A **popup** is a node under the graph's popup root, such as a menu, a tooltip, or a dialog. A popup is placed at a point, or next to an **anchor** node, on the side that fits within the graph's bounds. A popup closes when the user clicks outside it or presses Escape.

A **modal** popup, such as a dialog, blocks input to the nodes beneath it: while it is open, pointer events outside it are delivered to no node, and focus stays within it. A modal popup draws a dimming layer over the nodes beneath it.

## Rendering

`XUIGraph::Update` produces the graph's **draw list**: the primitives that draw its nodes and elements, in draw order, in pixels of the view, offset by its bounds' top-left corner. `XRenderer::RenderUIGraph` adds the draw list of the graph's last update to the current view of a frame.

A draw list holds:

| Primitive | Draws |
|---|---|
| **Box** | A rectangle with a fill color, a border width and color per edge, and a radius per corner, anti-aliased |
| **Glyph run** | Glyph quads from one glyph atlas page, each with a color, as signed distance field or coverage glyphs |
| **Image** | A rectangle of a surface, with a tint color, as a quad, or as nine quads for a nine-slice image, drawn within its fill: a rectangle for a linear fill, or a sector around a center for a radial fill |

Each primitive has a **clip rectangle**, the intersection of the padding boxes of its node's clipping ancestors, and of its node's own padding box when the primitive draws one of the node's elements and the node clips its contents, and an opacity, the product of its node's and its ancestors' opacities. A graphics backend draws a draw list in order, blending each primitive over the ones before it in premultiplied alpha, and needs no knowledge of nodes, layout, or text.

Glyph atlas pages are surfaces of the engine's graphics device. A glyph is added to an atlas page the first time it is drawn, and the next frame that draws the graph's draw list carries the glyph's pixels as a write to the page, which the graphics backend makes before it draws the draw list.

## Threads

A UI graph follows CanvasCore's [thread rules](../src/CanvasCore/README.md#threads). A UI graph, its nodes, and their elements are [live objects](../src/CanvasCore/README.md#live-objects) of its game session, called on its engine's [update thread](../src/CanvasCore/README.md#the-update-thread). A UI graph calls app code, its nodes' event handlers and its lists' and trees' `XUIItemSource` methods, on that thread, from inside its `XUIGraph::Update`, which its game's update runs, inside `XEngine::Update`: inside the world's `XWorld::Update` for a world's UI graph, and after the active world's update for a game's own UI graph. A handler may change any node of the graph. `XUIGraph::Update` processes the queued input messages in order, hit testing each against the layout of the previous update, then resolves styles, lays out, and builds the draw list, so the changes made during an update, by input or by handlers, show in its draw list.

## Future Directions

Directions the current design leaves room for. None are committed plans:

- **UI content in packages.** A bundle will describe UI graph nodes, with their elements, properties, classes, and [behavior bindings](Behaviors.md#behaviors-in-content), and instantiating it will add them under a node of a UI graph, as instantiating a bundle adds world objects to a world.
- **Overlays.** A world will declare the UI graphs it shows, and an app will push an overlay over the active world (see CanvasCore's [Future Directions](../src/CanvasCore/README.md#future-directions)).
- **Game input.** A game session's input pipeline will pass each input message to the active world's UI graphs before gameplay, through the same processing as `XUIGraph::SendInput`, and a gamepad's directions will move focus as the arrow keys do (see CanvasCore's [Future Directions](../src/CanvasCore/README.md#future-directions)).

## Open Issues

1. **Disabled nodes.** How a disabled node takes part in events and input: whether it raises events, whether hit testing stops at it so that it blocks input to what lies beneath it, whether events route through it, and whether a descendant can be enabled under a disabled ancestor.

## API Reference

The [API reference](CanvasCore/CanvasCore.md) describes each public interface and function: what each method does and the results it returns.

## Source Layout

| Path | Description |
|---|---|
| `docs/CanvasUI.md` | This spec |
| `src/Inc/CanvasCore.h` | Public header, shared with CanvasCore |
| `src/CanvasCore/UI*`, `src/CanvasCore/FontImpl.*`, `src/CanvasCore/TextLayout.*` | Implementation and internal headers, part of CanvasCore |
