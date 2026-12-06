# XLogger

The log sink an app passes to [`CreateEngine`](CanvasCore.md#createengine). The app implements `XLogger`; the engine holds it and logs to it, as do the objects the engine creates and the graphics plugins it loads. Canvas calls `Log` from any thread, concurrently, as the [thread rules](../../src/CanvasCore/README.md#threads) describe, so an implementation is safe to call that way.

Inherits `Gem::XGeneric`. Implemented by the app. The [log functions](CanvasCore.md#log-functions) call `Log` with a level.

```cpp
enum class LogLevel : uint8_t
{
    Trace = 0,
    Debug,
    Info,
    Warn,
    Error,
    Critical,
    Off
};
```

Levels are ordered from the least severe, `Trace`, to the most, `Critical`. `Off` is a threshold, above every level a message has.

## Methods

### Log

```cpp
void Log(LogLevel level, const char *format, va_list args);
```

Receives a message at `level`, as a `printf`-style format and its arguments. `format` and the strings in `args` are UTF-8. The implementation decides what to record, such as the messages at its level or above.

### SetLevel, GetLevel

```cpp
void SetLevel(LogLevel level);
LogLevel GetLevel();
```

Set and get the logger's threshold: the least severe level it records. Only the app calls them.

### Flush

```cpp
void Flush();
```

Writes out the messages the logger has buffered. Only the app calls it.
