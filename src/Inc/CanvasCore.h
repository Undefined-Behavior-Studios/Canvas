//================================================================================================
// CanvasCore
//
// Canvas uses row vectors throughout; see "Matrix and Quaternion Conventions" in the root README.
//================================================================================================

#pragma once
#include "CanvasMath.hpp"
#include "CanvasEnumFlags.h"
#include <cstdarg>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <new>
#include <string_view>
#include <type_traits>
#include <vector>

//------------------------------------------------------------------------------------------------
// SAL annotations.  MSVC supplies them through <sal.h>; other compilers get empty definitions
// so annotated declarations still compile.
#if defined(_MSC_VER)
  #include <sal.h>
#else
  #ifndef _In_
    #define _In_
  #endif
  #ifndef _In_opt_
    #define _In_opt_
  #endif
  #ifndef _In_z_
    #define _In_z_
  #endif
  #ifndef _Inout_
    #define _Inout_
  #endif
  #ifndef _Out_
    #define _Out_
  #endif
  #ifndef _Out_opt_
    #define _Out_opt_
  #endif
#endif

namespace Canvas
{

#if defined(_WIN32)
  #if defined(CANVASCORE_EXPORTS)
    #define CANVAS_API __declspec(dllexport)
  #else
    #define CANVAS_API __declspec(dllimport)
  #endif
#elif defined(__GNUC__) || defined(__clang__)
  #define CANVAS_API __attribute__((visibility("default")))
#else
  #define CANVAS_API
#endif

// Forward declarations
struct XWorld;
struct XSceneGraph;
struct XWorldObject;
struct XCamera;
struct XLight;
struct CameraDesc;
struct LightDesc;
struct XGfxBuffer;
struct XGfxMeshData;
struct XGfxMaterial;
struct XMeshInstance;
struct XWorldObjectTemplate;
struct XAssetLibrary;
struct XSkeletonInstance;
struct XSceneNode;
struct XSceneElement;
struct XAnimationController;
struct XGfxRenderQueue;
struct XGfxDevice;
struct XFont;
struct XUIGraph;
struct XUINode;
struct XUIElement;
struct XUITextElement;
struct GfxResourceAllocation;
struct XGfxSurface;
struct XGfxSwapChain;
struct XRenderer;
struct GfxBackgroundDesc;
struct GfxViewDesc;

//------------------------------------------------------------------------------------------------
// Light types (immutable - set at creation time)
enum class LightType : uint32_t
{
    Ambient = 0,
    Point = 1,
    Directional = 2,
    Spot = 3,
    Area = 4,
};

//------------------------------------------------------------------------------------------------
// Light flags (mutable - rendering hints)
enum class LightFlags : uint32_t
{
    None = 0,
    CastsShadows = 1 << 0,
    Enabled = 1 << 1,
};
CANVAS_ENUM_FLAG_OPERATORS(LightFlags)

//------------------------------------------------------------------------------------------------
// Log severity levels (ABI-safe, matches QLog::Level)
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

//------------------------------------------------------------------------------------------------
// XLogger - ABI-safe logging interface
struct XLogger : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XLogger, 0x7A3B8C4D9E2F1A5B);

    GEMMETHOD_(void, Log)(LogLevel level, const char * format, va_list args) = 0;
    GEMMETHOD_(void, SetLevel)(LogLevel level) = 0;
    GEMMETHOD_(LogLevel, GetLevel)() = 0;
    GEMMETHOD_(void, Flush)() = 0;
};

//------------------------------------------------------------------------------------------------
// XLogger helper functions

inline void LogTrace(XLogger* logger, const char * format, ...)
{
    if (logger)
    {
        va_list args;
        va_start(args, format);
        logger->Log(LogLevel::Trace, format, args);
        va_end(args);
    }
}

inline void LogDebug(XLogger* logger, const char * format, ...)
{
    if (logger)
    {
        va_list args;
        va_start(args, format);
        logger->Log(LogLevel::Debug, format, args);
        va_end(args);
    }
}

inline void LogInfo(XLogger* logger, const char * format, ...)
{
    if (logger)
    {
        va_list args;
        va_start(args, format);
        logger->Log(LogLevel::Info, format, args);
        va_end(args);
    }
}

inline void LogWarn(XLogger* logger, const char * format, ...)
{
    if (logger)
    {
        va_list args;
        va_start(args, format);
        logger->Log(LogLevel::Warn, format, args);
        va_end(args);
    }
}

inline void LogError(XLogger* logger, const char * format, ...)
{
    if (logger)
    {
        va_list args;
        va_start(args, format);
        logger->Log(LogLevel::Error, format, args);
        va_end(args);
    }
}

inline void LogCritical(XLogger* logger, const char * format, ...)
{
    if (logger)
    {
        va_list args;
        va_start(args, format);
        logger->Log(LogLevel::Critical, format, args);
        va_end(args);
    }
}

//================================================================================================
// Events - see docs/Events.md
//================================================================================================

struct XEngine;
struct XGameSession;
struct XGfxBackend;
struct XObject;
struct XBehaviorBinding;
struct XEventSource;
struct XEventHandler;

//------------------------------------------------------------------------------------------------
// The type of a Value.  Each value is permanent: a new type takes the next value.
enum class ValueType : uint32_t
{
    Bool = 0,
    Int,
    Float,
    Vector2,            // in Vector, with 0 in Z and W
    Vector3,            // in Vector, with 0 in W
    Vector4,
    Color,              // in Vector, linear RGBA
    String,             // UTF-8 text
    Enum,               // in Text, by value name
    AssetPath,          // UTF-8 text
    NodeReference,
    BindingReference,
    ObjectReference,
};

//------------------------------------------------------------------------------------------------
// A node: a world object, held weakly, and the index of one of its nodes.
struct NodeReference
{
    XWorldObject   *pObject;
    uint32_t        Index;
};

//------------------------------------------------------------------------------------------------
// One typed value, such as an event argument.  A reference value is a weak pointer.
struct Value
{
    ValueType Type;
    union
    {
        bool                Bool;
        int32_t             Int;
        float               Float;
        float               Vector[4];  // Vector2, Vector3, Vector4, Color
        const char         *Text;       // String, AssetPath, and Enum, by value name
        NodeReference       Node;       // NodeReference
        XBehaviorBinding   *pBinding;   // BindingReference
        XObject            *pObject;   // ObjectReference
    };
};

//------------------------------------------------------------------------------------------------
// The id XEngine::RegisterEventType assigns to an event type.  No event type has id 0.
using EventTypeId = uint32_t;

struct EventArgDesc
{
    const char         *Name;
    ValueType           Type;
    uint32_t            EnumValueCount;     // for an Enum argument, and 0 for any other
    const char *const  *pEnumValues;        // for an Enum argument, in order
};

struct EventTypeDesc
{
    const char          *Name;              // such as "Clicked"
    bool                 Bubbles;           // whether a UI node's event reaches its ancestors
    uint32_t             ArgCount;
    const EventArgDesc  *pArgs;
};

//------------------------------------------------------------------------------------------------
// The phase in which a handler is called.  A handler is added for Preview or Bubble; Target is
// the phase of the source itself.
enum class EventPhase : uint32_t
{
    Preview = 0,
    Target,
    Bubble,
};

// One occurrence of an event type.  Every handler on its route receives the same Event.
struct Event
{
    EventTypeId     Type;
    XEventSource   *pSource;        // weak pointer: the source that raised it
    uint32_t        ArgCount;
    const Value    *pArgs;          // in the order the type declares them
};

// Where an event's delivery is.  Each handler receives its own copy; Canvas reads back Handled.
struct EventState
{
    XEventSource   *pCurrent;       // weak pointer: the source whose handlers are being called
    EventPhase      Phase;
    bool            Handled;        // set by a handler to stop routing
};

//------------------------------------------------------------------------------------------------
struct
XEngine : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XEngine, 0xD5647C9AD2FAD9AE);

    // The engine's graphics device, which CreateEngine created with the engine's graphics backend,
    // and which the worlds and UI graphs of the engine's game session use; nullptr for an engine created
    // with no graphics backend.
    GEMMETHOD_(XGfxDevice *, GetGfxDevice)() = 0;
    // The engine's renderer, which CreateEngine created on the engine's graphics device; nullptr
    // for an engine created with no graphics backend.  See XRenderer.
    GEMMETHOD_(XRenderer *, GetRenderer)() = 0;

    // Makes a game session with no worlds in the engine, which retains it and updates it until
    // RemoveGameSession.  ppSession, which may be nullptr, receives a strong reference to it.
    GEMMETHOD(EmplaceGameSession)(const char *name, _Out_opt_ XGameSession **ppSession) = 0;
    // Takes a game session out of the engine, which no longer updates it and releases its
    // strong reference.  Returns Gem::Result::BadPointer when pSession is nullptr, and NotFound
    // when pSession is a game session that doesn't belong to the engine.
    GEMMETHOD(RemoveGameSession)(XGameSession *pSession) = 0;

    // Updates the engine's game session: its pending world activation, its active world, as
    // XWorld::Update does, and then its own UI graphs, as XUIGraph::Update does.  An engine with
    // several game sessions updates them in the order they were emplaced.  dtime is the real
    // time since the previous call, in seconds.  Returns Gem::Result::Unavailable when called
    // from inside Update, such as from an event handler, and the first failure of a game
    // session's update otherwise.
    GEMMETHOD(Update)(float dtime) = 0;

    // The engine's asset library, which the engine holds for its whole life.  Any thread may call
    // this method.  See XAssetLibrary.
    GEMMETHOD_(XAssetLibrary *, GetAssetLibrary)() = 0;

    // Text factory methods
    GEMMETHOD(CreateFont)(const uint8_t* pTTFData, size_t dataSize, const char * name, XFont** ppFont) = 0;

    // Registers an event type and returns its id in pId, which may be nullptr.  Registering a
    // name again with the same desc returns the same id, and a desc that differs fails with
    // Gem::Result::InvalidArg.  The engine copies desc.
    GEMMETHOD(RegisterEventType)(const EventTypeDesc &desc, _Out_opt_ EventTypeId *pId) = 0;
    // Returns Gem::Result::NotFound for a name no one has registered.
    GEMMETHOD(FindEventType)(_In_z_ const char *name, _Out_ EventTypeId *pId) = 0;

    // Object registration methods - ONLY call from XObject::Register/Unregister implementations
    // External code should call object->Register(engine), NOT engine->RegisterObject(object)
    GEMMETHOD(RegisterObject)(struct XObject *) = 0;
    GEMMETHOD(UnregisterObject)(struct XObject *) = 0;

    GEMMETHOD_(XLogger *, GetLogger)() = 0;
};

//------------------------------------------------------------------------------------------------
struct
XObject : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XObject, 0x0F591A906486AE5A);

    GEMMETHOD_(const char *, GetName)() = 0;
    GEMMETHOD_(void, SetName)(const char * szName) = 0;

    GEMMETHOD_(XEngine *, GetEngine)() = 0;
    GEMMETHOD_(const char *, GetTypeName)() = 0;

    // Public API for object registration - external code should call these methods
    GEMMETHOD(Register)(XEngine *pEngine) = 0;
    GEMMETHOD(Unregister)() = 0;
};

//------------------------------------------------------------------------------------------------
// XEventHandler - code that runs when an event reaches a source it was added to.  Implemented by
// the app, the game, or a script runtime; each source it is added to holds it.
struct
XEventHandler : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XEventHandler, 0xAF0B1A32CAA2B56D);

    // Called on the engine's update thread, from inside the RaiseEvent that delivers the event.
    GEMMETHOD_(void, Invoke)(const Event &event, EventState &state) = 0;

    // Returns true once the handler will never run again.  A source releases an expired handler
    // instead of calling it.
    GEMMETHOD_(bool, IsExpired)() = 0;
};

//------------------------------------------------------------------------------------------------
// XEventSource - an object that raises events and holds the handlers added to it.  World objects,
// UI nodes, and worlds expose it through QueryInterface.
struct
XEventSource : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XEventSource, 0x574E946489C8AAF2);

    GEMMETHOD_(XEngine *, GetEngine)() = 0;

    // Adds pHandler for one event type and phase, which is Preview or Bubble.  Returns
    // Gem::Result::AlreadyExists when it is already added for them, Gem::Result::NotFound for an
    // id the engine did not assign, and Gem::Result::InvalidArg for EventPhase::Target.
    GEMMETHOD(AddHandler)(EventTypeId type, _In_ XEventHandler *pHandler, EventPhase phase = EventPhase::Bubble) = 0;

    // Returns Gem::Result::NotFound when pHandler is not added for the type and phase.
    GEMMETHOD(RemoveHandler)(EventTypeId type, _In_ XEventHandler *pHandler, EventPhase phase = EventPhase::Bubble) = 0;

    // Delivers an event of type, with the arguments in the order the type declares them, before
    // it returns.  Returns Gem::Result::InvalidArg for arguments that do not match the type, and
    // Gem::Result::WrongThread, changing nothing, when called from a thread other than the
    // engine's update thread.
    GEMMETHOD(RaiseEvent)(EventTypeId type, uint32_t argCount, _In_reads_opt_(argCount) const Value *pArgs) = 0;
};

//------------------------------------------------------------------------------------------------
// Sentinel for an index that refers to nothing, such as the parent of a top-level template node,
// the parent of a root bone, or a bone name that FindBone does not find.
static constexpr uint32_t InvalidIndex = UINT32_MAX;

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4324) // structure padded due to alignment specifier (FloatQuaternion is alignas(16))
#endif // _MSC_VER

// A transform as scale, rotation, and translation, composed as scale * rotation * translation.
struct Transform
{
    Math::FloatVector4      Scale       = { 1.0f, 1.0f, 1.0f, 0.0f };
    Math::FloatQuaternion   Rotation;                                   // identity
    Math::FloatVector4      Translation = { 0.0f, 0.0f, 0.0f, 1.0f };

    // The matrix scale * rotation * translation.
    Math::FloatMatrix4x4 ToMatrix() const
    {
        Math::FloatMatrix4x4 m = Math::QuaternionToRotationMatrix(Rotation);

        // Scale each axis row: S * R.
        for (int c = 0; c < 4; ++c)
        {
            m[0][c] *= Scale.X;
            m[1][c] *= Scale.Y;
            m[2][c] *= Scale.Z;
        }

        m[3][0] = Translation.X;
        m[3][1] = Translation.Y;
        m[3][2] = Translation.Z;
        m[3][3] = 1.0f;  // Homogeneous coordinate
        return m;
    }
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif // _MSC_VER

//------------------------------------------------------------------------------------------------
// Animation descriptors - ABI-safe POD; no STL types.
// All pointer fields must remain valid for the duration of the XAssetLibrary call that takes
// them, which copies the data.
//
// A template's animation targets are the values its clips animate in each instance.  A track is
// the keys of one value over a clip's time; a clip pairs each of its tracks with the target
// it drives.
//------------------------------------------------------------------------------------------------

// The layout of an animated value.  A value of N components is N consecutive floats.
enum class AnimationValueType : uint32_t
{
    Float      = 0,     // 1 component
    Float2     = 1,     // 2 components
    Float3     = 2,     // 3 components
    Float4     = 3,     // 4 components
    Quaternion = 4,     // 4 components: a unit quaternion, as (X, Y, Z, W)
};

// The number of floats in a value of the given type, or 0 for a type outside the enum.
constexpr uint32_t AnimationValueComponents(AnimationValueType type) noexcept
{
    switch (type)
    {
    case AnimationValueType::Float:      return 1;
    case AnimationValueType::Float2:     return 2;
    case AnimationValueType::Float3:     return 3;
    case AnimationValueType::Float4:     return 4;
    case AnimationValueType::Quaternion: return 4;
    default:                             return 0;
    }
}

// What an animation target is, and the value type of every type but Value.  A scene node
// target is node Index + 1 of the instance, the node XSceneGraph::EmplaceWorldObject makes for
// template node Index; a
// bone target is bone Index of the skeleton instance for skeleton SkeletonIndex.
enum class AnimationTargetType : uint32_t
{
    SceneNodeTranslation = 0,   // Float3: the local translation, a point (W = 1)
    SceneNodeRotation    = 1,   // Quaternion: the local rotation
    SceneNodeScale       = 2,   // Float3: the local scale, a vector (W = 0)
    BoneTranslation      = 3,   // Float3: the local translation, a point (W = 1)
    BoneRotation         = 4,   // Quaternion: the local rotation
    BoneScale            = 5,   // Float3: the local scale, a vector (W = 0)
    Value                = 6,   // ValueType: a value the application reads from the controller
};

// How a track's value changes between two keys.
enum class AnimationInterpolation : uint32_t
{
    Linear = 0,     // linear; spherical linear for Quaternion
    Step   = 1,     // holds each key's value until the next key
    Cubic  = 2,     // a cubic polynomial per segment, from the track's coefficients
};

// One animation target of a template.
struct AnimationTargetDesc
{
    AnimationTargetType         Type          = AnimationTargetType::SceneNodeTranslation;
    uint32_t                    SkeletonIndex = InvalidIndex;  // bone targets only
    uint32_t                    Index         = InvalidIndex;  // scene node and bone targets only
    AnimationValueType          ValueType     = AnimationValueType::Float;  // Value targets only
};

// The keys of one animated value.  Values and coefficients are packed: each takes as many
// floats as ValueType has components.  Key times are in nondecreasing order, and two keys at the
// same time make the value change instantly at that time, to the later key's value.  The value
// at a time before the first key is the first key's value, and after the last key, the last key's.
//
// A Cubic track's segment i runs from key i to key i + 1.  With u = (t - Time[i]) /
// (Time[i + 1] - Time[i]), its value is Value[i] + C1 * u + C2 * u^2 + C3 * u^3.
// pCoefficients holds C1, C2, C3 for each segment in order: KeyCount - 1 segments of three
// values each.
struct AnimationTrackDesc
{
    AnimationValueType          ValueType     = AnimationValueType::Float;
    AnimationInterpolation      Interpolation = AnimationInterpolation::Linear;
    const float*                pTimes        = nullptr;    // KeyCount entries, seconds from clip start, in order
    const float*                pValues       = nullptr;    // KeyCount values
    const float*                pCoefficients = nullptr;    // Cubic only: 3 * (KeyCount - 1) values
    uint32_t                    KeyCount      = 0;
};

// One animation clip.  Track i drives the template's animation target pTrackTargets[i], whose
// value type is the track's.  While a clip plays, each of the template's animation targets takes
// the value of the clip's track that drives it.  A target the clip has no track for takes its
// value at instantiation: a scene node's or bone's transform property, or zero for a Value
// target.
struct AnimationClipDesc
{
    const char*                 Name          = nullptr;    // null-terminated
    float                       Duration      = 0.0f;       // seconds
    const AnimationTrackDesc*   pTracks       = nullptr;    // TrackCount entries
    const uint32_t*             pTrackTargets = nullptr;    // TrackCount animation target indices
    uint32_t                    TrackCount    = 0;
};

// Sentinel returned by XAnimationController::FindClip when no clip matches the name.
static constexpr uint32_t InvalidClipIndex = UINT32_MAX;

//------------------------------------------------------------------------------------------------
// XAnimationController - a behavior that animates the nodes and skeleton instances of a
// world object template's instance from baked animation clips.  It is not a spatial element: it has no bounds and is
// on no node.  The instance's world object holds it (see XWorldObject::GetAnimationController),
// and XWorld::Update ticks it while updating that world object, before the world object's
// scene elements, so animated values are in place before they are observed.
//
// One controller is created per instance of a template and holds its own playback state
// (time, active clip, blend), while the heavy keyframe data is shared on the template.  This
// makes it cheap to have many instances of one template animating independently - e.g. a
// hillside of windmills or a hallway of zombies each at a different point in the same clip.
//
// Supports immediate clip switching and cross-fade blending.  ResetToBindPose restores
// everything it animates to its value at instantiation (useful for editing tools and
// debugging).
//------------------------------------------------------------------------------------------------
struct
XAnimationController : public XObject
{
    GEM_INTERFACE_DECLARE(XAnimationController, 0xA7C3F2B841DE9506);

    // Advance playback by dtime seconds and write the resulting values onto their targets.
    // XWorld::Update calls it for each node of an active world object that holds a controller.
    GEMMETHOD(Update)(float dtime) = 0;

    // Query clips available from the world object template (indices 0..GetClipCount()-1).
    // FindClip returns InvalidClipIndex when no clip matches the name.
    GEMMETHOD_(uint32_t, GetClipCount)() = 0;
    GEMMETHOD_(const char *,    GetClipName)(uint32_t index) = 0;
    GEMMETHOD_(uint32_t, FindClip)(const char * name) = 0;

    // Playback.  blendDuration > 0 crossfades from the current pose.  Clips loop.
    // Returns InvalidArg if clipIndex >= GetClipCount() or clipName is not found.
    GEMMETHOD(Play)(uint32_t clipIndex, float blendDuration) = 0;
    GEMMETHOD(PlayByName)(const char * clipName, float blendDuration) = 0;
    GEMMETHOD_(void, Stop)() = 0;           // freeze at current pose

    // Restore everything the controller animates to its value at instantiation time.
    GEMMETHOD_(void, ResetToBindPose)() = 0;

    // The template's animation targets, by index.  GetTargetValue writes the target's value as last
    // applied by the controller, or its value at instantiation before then, to pValue: count
    // floats, as many as the target's value type has.  Returns OutOfRange for an index out of
    // range, and InvalidArg for any other count.
    GEMMETHOD_(uint32_t, GetTargetCount)() = 0;
    GEMMETHOD(GetTargetValue)(uint32_t targetIndex, _Out_ float *pValue, uint32_t count) = 0;

    // Time / state
    GEMMETHOD_(uint32_t, GetActiveClipIndex)() = 0;
    GEMMETHOD_(float,    GetTime)() = 0;
    GEMMETHOD_(void,     SetTime)(float seconds) = 0;
    GEMMETHOD_(bool,     IsPlaying)() = 0;
};

//------------------------------------------------------------------------------------------------
enum class AnimationAttribute : uint32_t
{
    // Transform attributes
    PositionX,
    PositionY,
    PositionZ,
    EulerRotationX,
    EulerRotationY,
    EulerRotationZ,
    QuaternionRotation,
    ScaleX,
    ScaleY,
    ScaleZ,

    // Material attributes
    DiffuseColor,
    AmbientColor,
    EmissiveColor,
    UOffset,
    VOffset,

    // Light attributes
    Color,
    Intensity,
    AttenuationConstant,
    AttenuationLinear,
    AttenuationQuadratic,
    Range,
    SpotInnerAngle,
    SpotOuterAngle,

    // Camera attributes
    NearClip,
    FarClip,
    FovAngle,
    AspectRatio,
    ExposureStops,
};

//------------------------------------------------------------------------------------------------
struct
XAnimation : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XAnimation, 0x2A83549FFDAF2D9D);

    GEMMETHOD(Evaluate(float animationTime, AnimationAttribute attribute, float *pValues)) = 0;
};

//------------------------------------------------------------------------------------------------
struct
XSceneNode : public XObject
{
    GEM_INTERFACE_DECLARE(XSceneNode, 0x4C64AA88C65079A6);

    // Makes a node as this node's last child, which retains it, and which belongs to this node's
    // world object for its whole life, appended to its nodes, as XWorldObject::AppendNode does.
    // Sets *ppNode, when ppNode is not nullptr, to a strong reference to the node, or to nullptr
    // on failure.
    GEMMETHOD(EmplaceChildNode)(_In_opt_z_ const char *name, _Out_opt_ XSceneNode **ppNode) = 0;

    // Each makes an element on this node from desc, or for a mesh instance from pMeshData,
    // which may be nullptr, and this node retains it until RemoveSceneElement.  Sets the out
    // pointer, when it is not nullptr, to a strong reference to the element, or to nullptr on
    // failure.
    GEMMETHOD(EmplaceCamera)(const CameraDesc &desc, _In_opt_z_ const char *name, _Out_opt_ XCamera **ppCamera) = 0;
    GEMMETHOD(EmplaceLight)(const LightDesc &desc, _In_opt_z_ const char *name, _Out_opt_ XLight **ppLight) = 0;
    GEMMETHOD(EmplaceMeshInstance)(_In_opt_ XGfxMeshData *pMeshData, _In_opt_z_ const char *name, _Out_opt_ XMeshInstance **ppMeshInstance) = 0;

    // Takes pElement off this node and releases this node's reference to it, which destroys it
    // unless another strong reference retains it.  The element then has no node.  Returns
    // Gem::Result::InvalidArg when pElement is not on this node.
    GEMMETHOD(RemoveSceneElement)(_In_ XSceneElement *pElement) = 0;

    // Returns a weak pointer to this node's parent, or nullptr for the root node of a top-level
    // world object, whose parent is internal to its world.
    GEMMETHOD_(XSceneNode *, GetParent)() = 0;
    GEMMETHOD_(XSceneNode *, GetFirstChild)() = 0;
    GEMMETHOD_(XSceneNode *, GetNextChild)(_In_ XSceneNode *pCurrent) = 0;
    GEMMETHOD_(XSceneNode *, GetPrevChild)(_In_ XSceneNode *pCurrent) = 0;
    GEMMETHOD_(XSceneNode *, FindChild)(_In_opt_z_ const char *name) = 0;

    GEMMETHOD_(const Transform &, GetLocalTransform)() const = 0;
    GEMMETHOD_(void, SetLocalTransform)(const Transform &transform) = 0;
    GEMMETHOD_(const Math::FloatQuaternion &, GetLocalRotation)() const = 0;
    GEMMETHOD_(const Math::FloatVector4 &, GetLocalTranslation)() const = 0;
    GEMMETHOD_(const Math::FloatVector4 &, GetLocalScale)() const = 0;
    GEMMETHOD_(void, SetLocalRotation)(const Math::FloatQuaternion &Rotation) = 0;
    GEMMETHOD_(void, SetLocalTranslation)(const Math::FloatVector4 &Translation) = 0;
    GEMMETHOD_(void, SetLocalScale)(const Math::FloatVector4 &Scale) = 0;

    GEMMETHOD_(const Math::FloatQuaternion, GetGlobalRotation)() = 0;
    GEMMETHOD_(const Math::FloatVector4, GetGlobalTranslation)() = 0;
    GEMMETHOD_(const Math::FloatMatrix4x4, GetGlobalMatrix)() = 0;
    GEMMETHOD_(const Math::FloatMatrix4x4, GetLocalMatrix)() = 0;

    // The elements on this node, in the order they were made
    GEMMETHOD_(uint32_t, GetElementCount)() = 0;
    GEMMETHOD_(XSceneElement *, GetElement)(uint32_t index) = 0;

    // Returns a weak pointer to the world object this node belongs to for its whole life: the
    // world object made with it, for a root node, or the world object of the node it was made
    // under.
    GEMMETHOD_(XWorldObject *, GetWorldObject)() = 0;

    // Returns the node's index in its world object's nodes.
    GEMMETHOD_(uint32_t, GetIndex)() = 0;
};

//------------------------------------------------------------------------------------------------
struct
XSceneElement : public XObject
{
    GEM_INTERFACE_DECLARE(XSceneElement, 0x0D953964BFA37BFF);

    // Returns a weak pointer to the node the element is on, or nullptr once it is off its node
    GEMMETHOD_(XSceneNode *, GetAttachedNode)() = 0;

    // Returns a weak pointer to the world object the element is on, which it belongs to for its
    // whole life, and the index of its node in that world object, or nullptr and InvalidIndex
    // once XWorldObject::RemoveSceneElement takes it off.
    GEMMETHOD_(XWorldObject *, GetWorldObject)() = 0;
    GEMMETHOD_(uint32_t, GetNode)() = 0;

    // Called by the node when the element is attached or node transforms become dirty
    // This is called both when binding and when transforms invalidate
    // Elements can query node transforms via GetAttachedNode() when needed
    GEMMETHOD(NotifyNodeContextChanged)(_In_ XSceneNode *pNode) = 0;

    GEMMETHOD(Update)(float dtime) = 0;

    // Element-local axis-aligned bounding box of the element's RENDERED
    // EXTENT.
    //
    // Returned in node-local coordinates -- transformed through the
    // attached node's global matrix to obtain a world-space AABB for
    // shadow-caster aggregation, frustum culling of renderables, or
    // spatial subdivision of the scene.
    //
    // The extent here is the element's physical region in space: a
    // mesh's vertex envelope, a future particle system's
    // emitter+lifetime envelope, a decal's projector volume.
    // Non-renderable elements (XLight, XCamera, ambient) return an
    // empty AABB so they contribute nothing to renderable aggregates.
    //
    // Their AREAS OF INFLUENCE -- point/spot light attenuation volumes,
    // camera view frusta -- are a separate concept reported by
    // GetLocalInfluenceBounds so that a shadow-region or frustum-cull
    // walk can union element bounds without per-element type checks.
    GEMMETHOD_(Math::AABB, GetLocalBounds)() const = 0;

    // Element-local axis-aligned bounding box of the element's AREA OF
    // INFLUENCE: the spatial region in which this element affects
    // rendering or simulation, but does not itself occupy as a
    // renderable.
    //
    //   Point light  -> attenuation cutoff sphere -> AABB
    //   Spot light   -> attenuation + cone        -> AABB
    //   Camera       -> view frustum              -> AABB
    //   Directional / ambient light -> empty (infinite, no spatial bound)
    //   XMeshInstance               -> empty (renderable-only, no influence)
    //
    // Aggregating shadow casters and aggregating light influences are
    // distinct queries served by separate methods (GetLocalBounds vs
    // GetLocalInfluenceBounds) so neither walk has to filter the other
    // out by inspecting element type.
    GEMMETHOD_(Math::AABB, GetLocalInfluenceBounds)() const = 0;
};

//------------------------------------------------------------------------------------------------
// How thoroughly a graphics device checks the work it is given. Each level includes the checks of
// the levels before it.
enum class GfxValidation : uint32_t
{
    Off,         // no validation
    DebugLayer,  // the graphics API's validation layer checks every call (D3D12: the debug layer)
    GpuBased,    // also checks shader work on the GPU (D3D12: GPU-based validation); much slower
};

//------------------------------------------------------------------------------------------------
// What an engine is created with.
struct EngineDesc
{
    XLogger        *pLogger = nullptr;                          // may be nullptr
    XGfxBackend    *pGraphicsBackend = nullptr;                 // nullptr for an engine with no graphics
    GfxValidation   GraphicsValidation = GfxValidation::Off;    // the validation of the engine's graphics device
};

//------------------------------------------------------------------------------------------------
// Exports

// Creates an engine.  With desc.pGraphicsBackend, the engine holds the backend, creates its
// graphics device with it, with desc.GraphicsValidation, and creates its renderer on that
// device; the failure of either fails CreateEngine.  On failure, *ppEngine is nullptr.
extern Gem::Result CANVAS_API CreateEngine(const EngineDesc &desc, XEngine **ppEngine);

// Loads the plugin library at path, such as CanvasGfx12.dll, and returns its plugin.  A loaded
// library stays loaded until the process exits.  On failure, *ppPlugin is nullptr.
extern Gem::Result CANVAS_API LoadPluginLibrary(const char *path, struct XPlugin **ppPlugin);

//------------------------------------------------------------------------------------------------
struct
XCamera : public XSceneElement
{
    GEM_INTERFACE_DECLARE(XCamera, 0x9001008F2D79ED7F);

    GEMMETHOD_(void, SetNearClip)(float nearClip) = 0;
    GEMMETHOD_(void, SetFarClip)(float nearClip) = 0;
    GEMMETHOD_(void, SetFovAngle)(float fovAngle) = 0;
    GEMMETHOD_(void, SetAspectRatio)(float aspectRatio) = 0;

    // Exposure compensation in photographic stops. 0.0 = 1x (neutral),
    // +1 doubles scene brightness, -1 halves it. Applied as a uniform
    // multiplier (exp2(stops)) in the composition / tone-map pass.
    GEMMETHOD_(void, SetExposureStops)(float stops) = 0;

    GEMMETHOD_(float, GetNearClip)() = 0;
    GEMMETHOD_(float, GetFarClip)() = 0;
    GEMMETHOD_(float, GetFovAngle)() = 0;
    GEMMETHOD_(float, GetAspectRatio)() = 0;
    GEMMETHOD_(float, GetExposureStops)() = 0;

    GEMMETHOD_(Math::FloatMatrix4x4, GetViewMatrix)() = 0;
    GEMMETHOD_(Math::FloatMatrix4x4, GetProjectionMatrix)() = 0;
    GEMMETHOD_(Math::FloatMatrix4x4, GetViewProjectionMatrix)() = 0;
};

//------------------------------------------------------------------------------------------------
struct
XLight : public XSceneElement
{
    GEM_INTERFACE_DECLARE(XLight, 0xDEA62C026BA5A0B2);

    // Immutable attributes (set at creation)
    GEMMETHOD_(LightType, GetType)() const = 0;

    // Mutable attributes
    GEMMETHOD_(void, SetColor)(const Math::FloatVector4& color) = 0;
    GEMMETHOD_(Math::FloatVector4, GetColor)() const = 0;

    GEMMETHOD_(void, SetIntensity)(float intensity) = 0;
    GEMMETHOD_(float, GetIntensity)() const = 0;

    GEMMETHOD_(void, SetFlags)(LightFlags flags) = 0;
    GEMMETHOD_(LightFlags, GetFlags)() const = 0;

    // Attenuation (for Point and Spot lights)
    GEMMETHOD_(void, SetRange)(float range) = 0;
    GEMMETHOD_(float, GetRange)() const = 0;

    GEMMETHOD_(void, SetAttenuation)(float constant, float linear, float quadratic) = 0;
    GEMMETHOD_(void, GetAttenuation)(float* pConstant, float* pLinear, float* pQuadratic) const = 0;

    // Spot light parameters (only valid for Spot lights)
    GEMMETHOD_(void, SetSpotAngles)(float innerAngle, float outerAngle) = 0;
    GEMMETHOD_(void, GetSpotAngles)(float* pInnerAngle, float* pOuterAngle) const = 0;

    // Shadow parameters - take effect only when the LightFlags::CastsShadows
    // bit is set and the backend supports shadow-casting for this light type.
    // The backend allocates and manages the underlying shadow map.

    // Square shadow-map resolution in texels. 0 selects the backend default
    // (currently 2048). Higher values trade VRAM + fill cost for sharper
    // shadow edges.
    GEMMETHOD_(void, SetShadowResolution)(uint32_t pixels) = 0;
    GEMMETHOD_(uint32_t, GetShadowResolution)() const = 0;

    // Self-shadowing bias knobs.
    //   constantBias   - added to the receiver's projected depth before
    //                    the shadow compare. Use small positive values
    //                    (e.g. 1e-4) to push receivers past their caster.
    //   slopeScaleBias - scaled by max(|ddx z|, |ddy z|) during the shadow
    //                    draw to compensate steep polygons.
    //   normalOffset   - in shadow-map texels; pushes the sample point
    //                    along the surface normal at compare time so
    //                    grazing-angle surfaces don't self-shadow.
    GEMMETHOD_(void, SetShadowDepthBias)(float constantBias, float slopeScaleBias, float normalOffset) = 0;
    GEMMETHOD_(void, GetShadowDepthBias)(float* pConstantBias, float* pSlopeScaleBias, float* pNormalOffset) const = 0;

    // Shadow frustum sizing for directional lights is NOT a light-side
    // concept and so has no API here.  A directional light is infinite;
    // the "where do we care about shadows" volume is a property of the
    // view (camera frustum + shadow distance) and / or scene spatial
    // subdivision.  Until that machinery lands the backend uses a fixed
    // generous default ortho extent sufficient for current test scenes.
    // See src/CanvasGfx12/Lib/RenderQueue12.cpp BuildDirectionalShadowMatrix
    // call sites for the interim constants.
};

//------------------------------------------------------------------------------------------------
// XSceneGraph - a world's scene graph: its world objects and its background.  The world creates
// its scene graph with itself and holds it for its whole life (see XWorld::GetSceneGraph).  A
// scene graph is an event source, which QueryInterface reaches as XEventSource, and raises
// ParentRemovedEvent and ObjectRemovedEvent from inside its world's XWorld::Update.
struct
XSceneGraph : public XObject
{
    GEM_INTERFACE_DECLARE(XSceneGraph, 0xD979B21EB86365D5);

    // Returns a weak pointer to the world that created the scene graph.
    GEMMETHOD_(XWorld *, GetWorld)() = 0;

    // Makes a world object in this scene graph, which retains it until RemoveWorldObject, with a
    // root node, node 0, named after the world object: an instance of pTemplate, whose root node
    // is the instance root and whose node i + 1 is template node i, or, when pTemplate is
    // nullptr, a world object with its root node alone, to which the app appends nodes.  The world object starts active and
    // at the top level, and is named name, or after pTemplate when name is nullptr.  ppObject,
    // which may be nullptr, receives a strong reference to it.  Returns Gem::Result::InvalidArg
    // when pTemplate was created by another engine.
    GEMMETHOD(EmplaceWorldObject)(_In_opt_ XWorldObjectTemplate *pTemplate, _In_opt_z_ const char *name, _Out_opt_ XWorldObject **ppObject) = 0;

    // A world object is active or inactive, and starts active.  XWorld::Update updates the active
    // world objects and leaves the inactive ones as they are.  Activating an active world object,
    // or deactivating an inactive one, changes nothing.  Each returns Gem::Result::NotFound when
    // pObject is not one of this scene graph's world objects.
    GEMMETHOD(ActivateObject)(_In_ XWorldObject *pObject) = 0;
    GEMMETHOD(DeactivateObject)(_In_ XWorldObject *pObject) = 0;

    // Puts pObject in this scene graph's deletion queue.  A queued world object stays in its
    // place, treated as inactive, and every reference to it stays valid until the start of the
    // world's next XWorld::Update, the deletion point, which deletes it: the world objects
    // attached to its nodes are due for removal and queued unless moved (see ParentRemovedEvent),
    // the scene graph announces each queued world object (see ObjectRemovedEvent), and then
    // deletes it, which frees its unique name and releases its nodes.  Using a world object after
    // its deletion is undefined.  Removing a queued world object changes nothing.  Returns
    // Gem::Result::NotFound when pObject is not one of this scene graph's world objects.
    GEMMETHOD(RemoveWorldObject)(_In_ XWorldObject *pObject) = 0;

    GEMMETHOD(SetUniqueName)(_In_ XWorldObject *pObject, _In_opt_z_ const char *uniqueName) = 0;
    GEMMETHOD_(XWorldObject *, FindObject)(_In_opt_z_ const char *uniqueName) = 0;

    // The background (what fills G-buffer pixels with no geometry).
    // Every scene graph has a background; the default for a newly created
    // world's scene graph is opaque black.  Stored by value; any surface
    // referenced by the desc (sky cubemaps) is held strongly for as long as
    // the background references it.  Pass nullptr to reset to the default.
    GEMMETHOD_(void, SetBackground)(const GfxBackgroundDesc *pDesc) = 0;
    // Returns the current background (never nullptr).
    GEMMETHOD_(const GfxBackgroundDesc *, GetBackground)() const = 0;
};

//------------------------------------------------------------------------------------------------
// XWorld - a scene graph, the UI graphs drawn over it, and the update that drives them.
struct
XWorld : public XObject
{
    GEM_INTERFACE_DECLARE(XWorld, 0x09490E88B825BF50);

    GEMMETHOD_(XGfxDevice *, GetDevice)() = 0;

    // Returns a weak pointer to the world's scene graph, which the world creates with itself and
    // holds for its whole life; never nullptr.
    GEMMETHOD_(XSceneGraph *, GetSceneGraph)() = 0;

    // Makes a UI graph of the world's screen-space UI, such as its HUD and menus, which the world
    // retains until RemoveUIGraph.  Update updates the world's UI graphs after the scene graph, in
    // the order they were emplaced; XRenderer::RenderUIGraph renders each into a view.  ppGraph,
    // which may be nullptr, receives a strong reference to it, or nullptr on failure.  A UI graph
    // shown independently of every world is made with XGameSession::EmplaceUIGraph.
    GEMMETHOD(EmplaceUIGraph)(_Out_opt_ XUIGraph **ppGraph) = 0;
    // Returns Gem::Result::NotFound when pGraph is not one of this world's
    // UI graphs.
    GEMMETHOD(RemoveUIGraph)(XUIGraph *pGraph) = 0;

    // Raises the scene graph's events since the previous Update, then updates the scene graph's
    // active world objects, then updates the world's UI graphs.
    // Returns Gem::Result::Unavailable when called from inside Update, such as from a handler of
    // the scene graph's events, and
    // Gem::Result::WrongThread when called from a thread other than the engine's update thread.
    GEMMETHOD(Update)(float dtime) = 0;
};

//------------------------------------------------------------------------------------------------
// XGameSession - one run of a game: its worlds and its own UI graphs.  Made by
// XEngine::EmplaceGameSession; XEngine::Update updates it.  An app usually runs one game session;
// an engine has several for separate runs that share its device and content, such as an
// editor's edit session beside a play-in-editor session.
struct
XGameSession : public XObject
{
    GEM_INTERFACE_DECLARE(XGameSession, 0x4A818CED834CD63F);

    // Makes a world in the game session, with no world objects, which uses the
    // engine's graphics device.  The session retains it until RemoveWorld.  ppWorld, which may
    // be nullptr, receives a strong reference to it.
    // Returns Gem::Result::Unavailable for an engine with no graphics device.
    GEMMETHOD(EmplaceWorld)(const char *name, _Out_opt_ XWorld **ppWorld) = 0;
    // Takes a world out of the game session, which releases its strong reference.  Removing the
    // active world leaves the session with no active world, and a pending activation of pWorld
    // is canceled.  Returns Gem::Result::BadPointer when pWorld is nullptr, and NotFound when
    // pWorld is not one of the session's worlds.
    GEMMETHOD(RemoveWorld)(XWorld *pWorld) = 0;
    // Makes one of the session's worlds the active world at the session's next update.  Returns
    // Gem::Result::BadPointer when pWorld is nullptr, and NotFound when pWorld is not one of the
    // session's worlds.
    GEMMETHOD(ActivateWorld)(XWorld *pWorld) = 0;
    // Returns the active world, or nullptr before the first activation.
    GEMMETHOD_(XWorld *, GetActiveWorld)() = 0;

    // Makes one of the session's own UI graphs, shown independently of every world, such as a
    // console.  The session updates its own UI graphs after its active world, in the order they
    // were added, and retains each until RemoveUIGraph.  ppGraph, which may be nullptr,
    // receives a strong reference to it.  Returns Gem::Result::Unavailable for an engine with no
    // graphics device.
    GEMMETHOD(EmplaceUIGraph)(_Out_opt_ XUIGraph **ppGraph) = 0;
    // Takes one of the session's own UI graphs out of the session, which releases its strong
    // reference.  Returns Gem::Result::BadPointer when pGraph is nullptr, and NotFound when
    // pGraph is not one of the session's own UI graphs.
    GEMMETHOD(RemoveUIGraph)(XUIGraph *pGraph) = 0;
};

//------------------------------------------------------------------------------------------------
// XWorldObject - the identity and state of something in a world, such as an instance of a
// world object template.  A world object holds its own nodes, each a name, a local transform,
// and a parent, in an array ordered parents first and addressed by index.  Node 0 is its root
// node, whose transform is the world object's, and whose parent is a node of another world
// object, or none at the top level.  Nodes are never removed or reparented, so an index stays
// valid for the world object's whole life.  A scene graph retains each of its world objects,
// and a world object retains the scene elements on its nodes.  Made in a scene graph by
// XSceneGraph::EmplaceWorldObject, and in that scene graph until it deletes it, after
// XSceneGraph::RemoveWorldObject or when its world is destroyed.  A world object is an event
// source, which QueryInterface reaches as XEventSource.
struct
XWorldObject : public XObject
{
    GEM_INTERFACE_DECLARE(XWorldObject, 0xCAAB124A586377BC);

    // Returns a weak pointer to the world the world object is in.
    GEMMETHOD_(XWorld *, GetWorld)() = 0;

    // Returns a weak pointer to the scene node of the world object's root node, node 0.
    GEMMETHOD_(XSceneNode *, GetRootSceneNode)() = 0;

    // The world object's nodes.  node is less than GetNodeCount; for any other index the getters
    // return nullptr, InvalidIndex, or the identity, SetNodeTransform changes nothing, and each
    // logs an error.  FindNode returns the index of the first node named name, or InvalidIndex
    // when there is none or name is nullptr.  GetNodeParent returns InvalidIndex for node 0,
    // whose parent is outside the world object.  GetNodeGlobalMatrix is the node's local matrix
    // times its parent's global matrix (row vectors), and node 0's parent is the node the world
    // object is attached to.
    GEMMETHOD_(uint32_t, GetNodeCount)() = 0;
    GEMMETHOD_(uint32_t, FindNode)(_In_opt_z_ const char *name) = 0;
    GEMMETHOD_(const char *, GetNodeName)(uint32_t node) = 0;
    GEMMETHOD_(uint32_t, GetNodeParent)(uint32_t node) = 0;
    GEMMETHOD_(const Transform &, GetNodeTransform)(uint32_t node) = 0;
    GEMMETHOD_(void, SetNodeTransform)(uint32_t node, const Transform &transform) = 0;
    GEMMETHOD_(const Math::FloatMatrix4x4, GetNodeGlobalMatrix)(uint32_t node) = 0;

    // Appends a node named name, with transform as its local transform, whose parent is node
    // parent of this world object.  Sets *pNode, when pNode is not nullptr, to the new node's
    // index, or to InvalidIndex on failure.  Returns Gem::Result::InvalidArg when parent is not
    // one of the world object's nodes.
    GEMMETHOD(AppendNode)(uint32_t parent, _In_opt_z_ const char *name, const Transform &transform, _Out_opt_ uint32_t *pNode) = 0;

    // Each makes a scene element on node node, from desc, or for a mesh instance from pMeshData,
    // which may be nullptr.  The world object retains the element until RemoveSceneElement, and
    // the element belongs to it for its whole life.  Sets the out pointer, when it is not
    // nullptr, to a strong reference to the element, or to nullptr on failure.  Returns
    // Gem::Result::InvalidArg when node is not one of the world object's nodes.
    GEMMETHOD(EmplaceCamera)(const CameraDesc &desc, uint32_t node, _In_opt_z_ const char *name, _Out_opt_ XCamera **ppCamera) = 0;
    GEMMETHOD(EmplaceLight)(const LightDesc &desc, uint32_t node, _In_opt_z_ const char *name, _Out_opt_ XLight **ppLight) = 0;
    GEMMETHOD(EmplaceMeshInstance)(_In_opt_ XGfxMeshData *pMeshData, uint32_t node, _In_opt_z_ const char *name, _Out_opt_ XMeshInstance **ppMeshInstance) = 0;

    // Takes pElement off its node and releases the world object's reference to it, which
    // destroys it unless another strong reference retains it.  Returns Gem::Result::InvalidArg
    // when pElement is not on one of the world object's nodes.
    GEMMETHOD(RemoveSceneElement)(_In_ XSceneElement *pElement) = 0;

    // The scene elements on the world object's nodes, in the order they were made.
    GEMMETHOD_(uint32_t, GetElementCount)() = 0;
    GEMMETHOD_(XSceneElement *, GetElement)(uint32_t index) = 0;

    // Returns a weak pointer to the world object's animation controller, which instantiation
    // makes when its template has animation clips, or nullptr.
    GEMMETHOD_(XAnimationController *, GetAnimationController)() = 0;

    // Attaches the world object to node node of pObject, a world object in the same scene graph:
    // its root node's parent becomes that node, keeping either the root node's local transform
    // or its world transform.  Neither world object's nodes change, and the world objects
    // attached to its nodes move with it.  Move(nullptr, 0, keepWorldTransform) returns it to
    // the top level.  Returns Gem::Result::InvalidArg when pObject is nullptr and node is not 0,
    // pObject was created by another engine or is in another scene graph, node is not one of
    // pObject's nodes, or pObject is this world object or attached to it, directly or in turn.
    GEMMETHOD(Move)(_In_opt_ XWorldObject *pObject, uint32_t node, bool keepWorldTransform) = 0;

    // Sets *ppObject to a weak pointer to the world object this one is attached to, and *pNode
    // to the index of the node it is attached to, its root node's parent; nullptr and 0 at the
    // top level.  Either pointer may be nullptr.
    GEMMETHOD_(void, GetParent)(_Out_opt_ XWorldObject **ppObject, _Out_opt_ uint32_t *pNode) = 0;

    GEMMETHOD_(const char *, GetUniqueName)() = 0;
};

//------------------------------------------------------------------------------------------------
// XSkeletonInstance - the pose of one skeleton in one instance of a world object template.
//
// A skeleton instance is bound to a scene node, the node whose space the skeleton is in:
// bone matrices are relative to that node, and a bone's world matrix is its bone matrix
// times the node's global matrix.  Bones are not scene nodes.  Each bone holds a local
// transform relative to its parent bone (or, for a root bone, to the node): the position and
// rotation of its joint, the point it pivots about.  Bone matrices compose them parents first.
//
// Each socket is a scene node, a child of the skeleton instance's node, with a local
// transform relative to a bone; the skeleton instance composes it with the bone's matrix to
// set the socket node's transform.  Content under a socket follows the bone.  Update(dtime),
// which XWorld::Update calls while updating the world object the skeleton instance's node
// belongs to, recomputes the bone matrices and socket transforms when the pose changed.
//------------------------------------------------------------------------------------------------
struct
XSkeletonInstance : public XSceneElement
{
    GEM_INTERFACE_DECLARE(XSkeletonInstance, 0x9F56776DB681F143);

    GEMMETHOD_(uint32_t, GetBoneCount)() const = 0;
    GEMMETHOD_(const char *, GetBoneName)(uint32_t index) const = 0;
    GEMMETHOD_(uint32_t, GetBoneParent)(uint32_t index) const = 0;    // InvalidIndex for a root bone
    GEMMETHOD_(uint32_t, FindBone)(const char *name) const = 0;        // InvalidIndex when absent

    // A bone's local transform, relative to its parent bone.
    // Return InvalidArg for an index out of range.
    GEMMETHOD(GetBoneLocalTransform)(uint32_t index, Transform *pTransform) const = 0;
    GEMMETHOD(SetBoneLocalTransform)(uint32_t index, const Transform *pTransform) = 0;

    // Restores every bone to the skeleton's rest transform.
    GEMMETHOD_(void, ResetToRestPose)() = 0;

    // A bone's matrix in skeleton space: relative to the skeleton instance's node.
    // Returns identity for an index out of range.
    GEMMETHOD_(Math::FloatMatrix4x4, GetBoneMatrix)(uint32_t index) = 0;
};

//------------------------------------------------------------------------------------------------
// Skin binding: connects a mesh instance to the bones of a skeleton instance.  The skin's bones
// are the skeleton bones the mesh's bone-index vertex stream references, in the skin's own
// order: skin bone i is skeleton bone pSkeletonBoneIndices[i], and pInvBindPoses[i] maps the
// mesh's geometry space to that bone's space at bind time.  BoneCount entries each; they are
// copied on SetSkinBinding.
struct SkinBindingDesc
{
    XSkeletonInstance*              pSkeleton            = nullptr;
    uint32_t                        BoneCount            = 0;
    const uint32_t*                 pSkeletonBoneIndices = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses        = nullptr;
};

//------------------------------------------------------------------------------------------------
struct
XMeshInstance : public XSceneElement
{
    GEM_INTERFACE_DECLARE(XMeshInstance, 0x5E7AED25E5DA0DCB);

    GEMMETHOD_(XGfxMeshData *, GetMeshData)() = 0;
    GEMMETHOD_(void, SetMeshData)(XGfxMeshData *pMesh) = 0;

    // Skin binding; pass nullptr or BoneCount==0 to clear.
    GEMMETHOD(SetSkinBinding)(const SkinBindingDesc *pDesc) = 0;
    GEMMETHOD_(uint32_t, GetSkinBoneCount)() const = 0;
    GEMMETHOD_(XSkeletonInstance*, GetSkinSkeleton)() const = 0;
    GEMMETHOD_(uint32_t, GetSkinSkeletonBoneIndex)(uint32_t index) const = 0;     // InvalidIndex out of range
    GEMMETHOD_(const Math::FloatMatrix4x4*, GetSkinInvBindPose)(uint32_t index) const = 0;

    // Writes the skin palette: for each skin bone, the matrix that maps the mesh's geometry space
    // to world space in the skeleton's current pose (InvBindPose * bone matrix * the skeleton
    // node's global matrix).  count must equal GetSkinBoneCount().
    GEMMETHOD(ComputeSkinMatrices)(Math::FloatMatrix4x4 *pMatrices, uint32_t count) = 0;
};

//------------------------------------------------------------------------------------------------
// XWorldObjectTemplate - an asset that XSceneGraph::EmplaceWorldObject instantiates as a world object,
// created by XAssetLibrary::CreateWorldObjectTemplate.
//
// A template holds tables, indexed from 0: template nodes, the meshes, cameras, and lights on
// them, skeletons, animation targets, and animation clips.  Template nodes are listed parents
// first.  Instantiating a template creates one scene node per template node, under an instance
// root, with its elements; one skeleton instance per skeleton; and, when the template has clips,
// one animation controller.  Every instance shares the template's device resources (mesh data,
// materials, textures), which the template retains.  A template does not change once created, and
// any thread may call its methods.
//------------------------------------------------------------------------------------------------
struct
XWorldObjectTemplate : public XObject
{
    GEM_INTERFACE_DECLARE(XWorldObjectTemplate, 0x4D02B0BE96647D59);

    // The device resources the template retains, which every instance shares.
    GEMMETHOD_(uint32_t, GetMeshDataCount)() = 0;
    GEMMETHOD_(XGfxMeshData *, GetMeshData)(uint32_t index) = 0;
    GEMMETHOD_(uint32_t, GetMaterialCount)() = 0;
    GEMMETHOD_(XGfxMaterial *, GetMaterial)(uint32_t index) = 0;
    GEMMETHOD_(uint32_t, GetTextureCount)() = 0;
    GEMMETHOD_(XGfxSurface *, GetTexture)(uint32_t index) = 0;

    // Template nodes.  GetNodeParent returns InvalidIndex for a top-level node or a socket on
    // a skeleton in the space of the instance root, whose scene nodes are children of the
    // instance root.  GetNodeTransform writes a socket's transform at its bone's rest pose, and
    // returns InvalidArg for an index out of range.
    GEMMETHOD_(uint32_t, GetNodeCount)() = 0;
    GEMMETHOD_(const char *, GetNodeName)(uint32_t index) = 0;
    GEMMETHOD_(uint32_t, GetNodeParent)(uint32_t index) = 0;
    GEMMETHOD(GetNodeTransform)(uint32_t index, Transform *pTransform) = 0;

    GEMMETHOD_(uint32_t, GetSkeletonCount)() = 0;
    GEMMETHOD_(uint32_t, GetCameraCount)() = 0;

    GEMMETHOD_(uint32_t, GetAnimationClipCount)() = 0;
    GEMMETHOD_(const char *, GetAnimationClipName)(uint32_t index) = 0;

    // Axis-aligned bounding box of the template's meshes at rest, relative to the instance root.
    GEMMETHOD_(Math::AABB, GetBounds)() = 0;
};

//------------------------------------------------------------------------------------------------
// World object template descriptors - ABI-safe POD; no STL types.  Every pointer field must
// remain valid for the duration of the XAssetLibrary::CreateWorldObjectTemplate call that takes
// it, which copies the data.  An index names an entry of a table of the same
// WorldObjectTemplateDesc.
//------------------------------------------------------------------------------------------------

// A template node.  ParentIndex is the index of an earlier node, or InvalidIndex for a top-level
// node, whose scene node is a child of the instance root.
//
// A node whose ParentSkeletonIndex names a skeleton is a socket: its transform follows bone
// ParentBoneIndex of that skeleton, offset by LocalTransform, which is relative to the bone.  A
// socket's ParentIndex is InvalidIndex, and its scene node is a child of the skeleton's node,
// which is an earlier node, or of the instance root for a skeleton in its space.  Like every
// Canvas transform, a socket's transform is a translation, rotation, and scale, with no shear:
// it composes the rotations and the scales of the bone and its ancestors separately.
struct TemplateNodeDesc
{
    const char*         Name                = nullptr;
    uint32_t            ParentIndex         = InvalidIndex;
    uint32_t            ParentSkeletonIndex = InvalidIndex;  // InvalidIndex: not a socket
    uint32_t            ParentBoneIndex     = InvalidIndex;
    Transform           LocalTransform;
};

// A mesh on a template node: mesh data of the template, placed on the node.  A skinned mesh
// names a skeleton and binds its BoneCount skin bones to the skeleton's bones (see
// SkinBindingDesc).
struct TemplateMeshDesc
{
    const char*                     Name                 = nullptr;
    uint32_t                        NodeIndex            = InvalidIndex;
    uint32_t                        MeshDataIndex        = InvalidIndex;
    uint32_t                        SkeletonIndex        = InvalidIndex;  // InvalidIndex: unskinned
    uint32_t                        BoneCount            = 0;
    const uint32_t*                 pSkeletonBoneIndices = nullptr;
    const Math::FloatMatrix4x4*     pInvBindPoses        = nullptr;
};

// What XSceneNode::EmplaceCamera makes a camera from: the properties XCamera gets and sets.
struct CameraDesc
{
    float           NearClip      = 0.1f;
    float           FarClip       = 1000.0f;
    float           FovAngle      = static_cast<float>(Math::Pi / 4);
    float           AspectRatio   = 16.0f / 9.0f;
    float           ExposureStops = 0.0f;
};

// A camera on a template node.
struct TemplateCameraDesc
{
    const char*     Name      = nullptr;
    uint32_t        NodeIndex = InvalidIndex;
    CameraDesc      Camera;
};

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4324) // structure padded due to alignment specifier (FloatVector4 is alignas(16))
#endif // _MSC_VER

// What XSceneNode::EmplaceLight makes a light from: its type, which stays as made, and the
// properties XLight gets and sets.
struct LightDesc
{
    LightType           Type                 = LightType::Point;
    Math::FloatVector4  Color                = { 1.0f, 1.0f, 1.0f, 1.0f };
    float               Intensity            = 1.0f;
    LightFlags          Flags                = LightFlags::Enabled;
    float               Range                = 100.0f;
    float               AttenuationConstant  = 1.0f;
    float               AttenuationLinear    = 0.0f;
    float               AttenuationQuadratic = 0.0f;
    float               SpotInnerAngle       = 0.785398f;  // radians
    float               SpotOuterAngle       = 1.047198f;  // radians
};

// A light on a template node.
struct TemplateLightDesc
{
    const char*         Name      = nullptr;
    uint32_t            NodeIndex = InvalidIndex;
    LightDesc           Light;
};

// A skeleton bone.  ParentIndex is a bone index in the same skeleton, less than the bone's
// own index, or InvalidIndex for a root bone.  RestTransform is relative to the parent
// bone, or for a root bone to the skeleton's node.
struct TemplateBoneDesc
{
    const char*         Name          = nullptr;
    uint32_t            ParentIndex   = InvalidIndex;
    Transform           RestTransform;
};

// A skeleton, in the space of a template node, whose scene node holds each instance's skeleton
// instance.  NodeIndex InvalidIndex puts the skeleton in the space of the instance root.
struct TemplateSkeletonDesc
{
    const char*                 Name       = nullptr;
    uint32_t                    NodeIndex  = InvalidIndex;
    uint32_t                    BoneCount  = 0;
    const TemplateBoneDesc*     pBones     = nullptr;
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif // _MSC_VER


// The tables of a world object template.  Each table is a count and a pointer to that many
// entries, which may be nullptr when the count is 0.  Meshes name mesh data by its index in
// ppMeshData; the template retains every resource of ppMeshData, ppMaterials, and ppTextures,
// which belong to the engine's graphics device.  A template has at least one node.
struct WorldObjectTemplateDesc
{
    uint32_t                        MeshDataCount        = 0;
    XGfxMeshData* const*            ppMeshData           = nullptr;
    uint32_t                        MaterialCount        = 0;
    XGfxMaterial* const*            ppMaterials          = nullptr;
    uint32_t                        TextureCount         = 0;
    XGfxSurface* const*             ppTextures           = nullptr;

    uint32_t                        NodeCount            = 0;
    const TemplateNodeDesc*         pNodes               = nullptr;
    uint32_t                        MeshCount            = 0;
    const TemplateMeshDesc*         pMeshes              = nullptr;
    uint32_t                        CameraCount          = 0;
    const TemplateCameraDesc*       pCameras             = nullptr;
    uint32_t                        LightCount           = 0;
    const TemplateLightDesc*        pLights              = nullptr;
    uint32_t                        SkeletonCount        = 0;
    const TemplateSkeletonDesc*     pSkeletons           = nullptr;

    uint32_t                        AnimationTargetCount = 0;
    const AnimationTargetDesc*      pAnimationTargets    = nullptr;
    uint32_t                        AnimationClipCount   = 0;
    const AnimationClipDesc*        pAnimationClips      = nullptr;
};

//------------------------------------------------------------------------------------------------
// XAssetLibrary - the engine's asset library, which creates assets from descriptions.  The
// engine holds it for its whole life (see XEngine::GetAssetLibrary), and any thread may call its
// methods.
//------------------------------------------------------------------------------------------------
struct
XAssetLibrary : public XObject
{
    GEM_INTERFACE_DECLARE(XAssetLibrary, 0x3B0F98F862D81F8F);

    // Creates a world object template from desc, which it copies, and writes a strong reference
    // to it to *ppTemplate.  name, which may be nullptr, becomes the template's name.  On
    // failure, which logs the entry at fault, *ppTemplate is set to nullptr, and the result is:
    //   - Gem::Result::BadPointer: a table, a nested array, or a resource of ppMeshData,
    //     ppMaterials, or ppTextures is nullptr where its count requires one.
    //   - Gem::Result::OutOfRange: an index names no entry of its table, a node's parent is not
    //     an earlier node, a bone's parent is not an earlier bone, a socket's skeleton is on a
    //     later node, or a clip's track drives a target that does not exist.
    //   - Gem::Result::AlreadyExists: a scene node or bone animation target has the same type
    //     and transform as an earlier one.
    //   - Gem::Result::InvalidArg: the template has no nodes, a socket has a ParentIndex, a
    //     skeleton has no bones, a mesh's skin data is inconsistent with its skeleton, an
    //     animation target or track has an unknown type or interpolation, a track's key times are
    //     out of order, or a clip drives a target with a track of another value type or with more
    //     than one track.
    GEMMETHOD(CreateWorldObjectTemplate)(const WorldObjectTemplateDesc &desc, _In_opt_z_ const char *name,
        _Out_ XWorldObjectTemplate **ppTemplate) = 0;
};

//================================================================================================
// UI Graph - Hierarchical UI/HUD elements with dirty tracking
//================================================================================================

//------------------------------------------------------------------------------------------------
// XFont - Font resource interface
//------------------------------------------------------------------------------------------------

struct XFont : public XObject
{
    GEM_INTERFACE_DECLARE(XFont, 0x7C3F5B8A2E1D9F06);

    GEMMETHOD_(float, GetAscender)() = 0;
    GEMMETHOD_(float, GetDescender)() = 0;
    GEMMETHOD_(float, GetLineGap)() = 0;
    GEMMETHOD_(uint16_t, GetUnitsPerEm)() = 0;
};

//------------------------------------------------------------------------------------------------
// A UI color: red, green, blue, and alpha, each from 0 to 1, with straight alpha.  Four plain
// floats, as UI colors are stored and passed along, not computed with.
//------------------------------------------------------------------------------------------------

struct UIColor
{
    float RGBA[4] = {};
};

//------------------------------------------------------------------------------------------------
// Text layout configuration
//------------------------------------------------------------------------------------------------

struct TextLayoutConfig
{
    UIColor Color = { 1.0f, 1.0f, 1.0f, 1.0f };
    float FontSize;              // Size in UI units
    float LineHeight;            // Multiplier of font's line gap
    bool DisableKerning;

    TextLayoutConfig()
        : FontSize(16.0f), LineHeight(1.0f), DisableKerning(false)
    {}
};

//------------------------------------------------------------------------------------------------
// A rectangle in whole pixels, with the origin at the top-left corner of the surface or view it
// lies in and y increasing downward.  Right and Bottom are one past the last column and row.
struct UIPixelRect
{
    int32_t Left = 0;
    int32_t Top = 0;
    int32_t Right = 0;
    int32_t Bottom = 0;
};

//------------------------------------------------------------------------------------------------

// A length for each edge of a UI node's box, in UI units, such as its border widths
struct UIEdges
{
    float Left = 0.0f;
    float Top = 0.0f;
    float Right = 0.0f;
    float Bottom = 0.0f;
};

// The color of each edge of a UI node's border
struct UIBorderColors
{
    UIColor Left;
    UIColor Top;
    UIColor Right;
    UIColor Bottom;
};

// A radius for each corner of a UI node's box, in UI units
struct UICornerRadii
{
    float TopLeft = 0.0f;
    float TopRight = 0.0f;
    float BottomRight = 0.0f;
    float BottomLeft = 0.0f;
};

//------------------------------------------------------------------------------------------------
enum class UIElementType : uint32_t
{
    Root = 0,
    Text,
};

//================================================================================================
// UI Graph - Hierarchical UI/HUD elements with dirty tracking
//================================================================================================

//------------------------------------------------------------------------------------------------
struct XUIElement : public XObject
{
    GEM_INTERFACE_DECLARE(XUIElement, 0x2D87A282574E635C);

    GEMMETHOD_(UIElementType, GetType)() const = 0;
    GEMMETHOD_(bool, IsVisible)() const = 0;
    GEMMETHOD_(void, SetVisible)(bool visible) = 0;

    // The node the element is on, or nullptr after XUINode::RemoveUIElement
    GEMMETHOD_(XUINode*, GetAttachedNode)() = 0;

    // Signed 2D offset relative to the parent UI node
    GEMMETHOD_(const Math::FloatVector2&, GetLocalOffset)() const = 0;
    GEMMETHOD_(void, SetLocalOffset)(const Math::FloatVector2& offset) = 0;
};

//------------------------------------------------------------------------------------------------
struct XUITextElement : public XUIElement
{
    GEM_INTERFACE_DECLARE(XUITextElement, 0x66E290B5CFF22547);

    GEMMETHOD_(void, SetText)(const char * utf8Text) = 0;
    GEMMETHOD_(const char *, GetText)() const = 0;
    GEMMETHOD_(void, SetFont)(XFont* pFont) = 0;
    GEMMETHOD_(void, SetLayoutConfig)(const TextLayoutConfig& config) = 0;
    GEMMETHOD_(const TextLayoutConfig&, GetLayoutConfig)() const = 0;
};

//------------------------------------------------------------------------------------------------
struct XUINode : public XObject
{
    GEM_INTERFACE_DECLARE(XUINode, 0x7D83FD6DE119D561);

    // Makes a node in this node's UI graph as this node's last child, which retains it.  Sets
    // *ppNode, when ppNode is not nullptr, to a strong reference to the node, or to nullptr on
    // failure.
    GEMMETHOD(EmplaceChildNode)(_In_opt_z_ const char* name, _Out_opt_ XUINode** ppNode) = 0;

    // Moves this node, with its subtree, in one step, transferring its retention from its parent
    // to pNewParent.  Makes it a child of pNewParent, just before pBefore, or last when pBefore
    // is nullptr.  A queued node stays queued.  Returns Gem::Result::InvalidArg when pNewParent
    // is nullptr, pBefore is not a child of pNewParent, this node is its UI graph's root node,
    // or the new parent is in another UI graph or in this node's subtree.
    GEMMETHOD(Move)(_In_ XUINode* pNewParent, _In_opt_ XUINode* pBefore = nullptr) = 0;

    // Puts this node, with its subtree, in its UI graph's deletion queue.  The node stays in
    // its place, is not drawn, and handles no events.  At the start of the UI graph's next
    // update, the graph raises RemovedEvent on it, then deletes it; using it after that is
    // undefined.  Removing a queued node, or a node in a queued node's subtree, changes nothing.
    // Returns Gem::Result::InvalidArg when this node is its UI graph's root node, and
    // Gem::Result::OutOfMemory when it cannot be queued.
    GEMMETHOD(Remove)() = 0;
    GEMMETHOD_(XUINode*, GetParent)() = 0;
    GEMMETHOD_(XUINode*, GetFirstChild)() = 0;
    GEMMETHOD_(XUINode*, GetNextSibling)() = 0;

    GEMMETHOD_(const Math::FloatVector2&, GetLocalPosition)() const = 0;
    GEMMETHOD_(void, SetLocalPosition)(const Math::FloatVector2& position) = 0;
    GEMMETHOD_(Math::FloatVector2, GetGlobalPosition)() = 0;

    // Box properties
    GEMMETHOD_(const Math::FloatVector2&, GetSize)() const = 0;
    GEMMETHOD_(void, SetSize)(const Math::FloatVector2& size) = 0;
    GEMMETHOD_(const UIColor&, GetBackgroundColor)() const = 0;
    GEMMETHOD_(void, SetBackgroundColor)(const UIColor& color) = 0;
    GEMMETHOD_(const UIEdges&, GetBorderWidths)() const = 0;
    GEMMETHOD_(void, SetBorderWidths)(const UIEdges& widths) = 0;
    GEMMETHOD_(const UIBorderColors&, GetBorderColors)() const = 0;
    GEMMETHOD_(void, SetBorderColors)(const UIBorderColors& colors) = 0;
    GEMMETHOD_(void, SetBorderColor)(const UIColor& color) = 0;
    GEMMETHOD_(const UICornerRadii&, GetCornerRadii)() const = 0;
    GEMMETHOD_(void, SetCornerRadii)(const UICornerRadii& radii) = 0;
    GEMMETHOD_(float, GetOpacity)() const = 0;
    GEMMETHOD_(void, SetOpacity)(float opacity) = 0;

    // Visibility, clipping, hit testing, and draw order
    GEMMETHOD_(bool, IsVisible)() const = 0;
    GEMMETHOD_(void, SetVisible)(bool visible) = 0;
    GEMMETHOD_(bool, GetClipsContents)() const = 0;
    GEMMETHOD_(void, SetClipsContents)(bool clipsContents) = 0;
    GEMMETHOD_(bool, IsHitTestable)() const = 0;
    GEMMETHOD_(void, SetHitTestable)(bool hitTestable) = 0;
    GEMMETHOD_(int32_t, GetLayer)() const = 0;
    GEMMETHOD_(void, SetLayer)(int32_t layer) = 0;

    // Makes a text element on this node, with no text and no font, which this node retains
    // until RemoveUIElement.  Sets *ppElement, when ppElement is not nullptr, to a strong
    // reference to the element, or to nullptr on failure.
    GEMMETHOD(EmplaceUITextElement)(_In_opt_z_ const char* name, _Out_opt_ XUITextElement** ppElement) = 0;

    // Takes pElement off this node and releases this node's reference to it, which destroys it
    // unless another strong reference retains it.  The element then has no node.  Returns
    // Gem::Result::InvalidArg when pElement is not on this node.
    GEMMETHOD(RemoveUIElement)(_In_ XUIElement* pElement) = 0;

    // The elements on this node, in the order they were made
    GEMMETHOD_(uint32_t, GetElementCount)() = 0;
    GEMMETHOD_(XUIElement*, GetElement)(uint32_t index) = 0;
};

//------------------------------------------------------------------------------------------------
struct XUIGraph : public XObject
{
    GEM_INTERFACE_DECLARE(XUIGraph, 0x0077A144957FA537);

    GEMMETHOD_(XGfxDevice *, GetDevice)() = 0;
    GEMMETHOD_(XUINode*, GetRootNode)() = 0;

    // The graph's bounds: a rectangle in the pixels of the view it renders into, which the root
    // node fills from the next update, and which may extend past the view.  Empty by default.
    // Returns Gem::Result::InvalidArg, and keeps the bounds, when Right is less than Left or
    // Bottom is less than Top.
    GEMMETHOD_(UIPixelRect, GetBounds)() = 0;
    GEMMETHOD(SetBounds)(const UIPixelRect &bounds) = 0;

    // The pixels of the view in one UI unit, 1 by default.  Every UI length is in UI
    // units.  Returns Gem::Result::InvalidArg, and keeps the scale, unless scale is finite and
    // greater than 0.
    GEMMETHOD_(float, GetScale)() = 0;
    GEMMETHOD(SetScale)(float scale) = 0;

    // Returns Gem::Result::WrongThread when called from a thread other than the engine's
    // update thread.
    GEMMETHOD(Update)() = 0;
};

//------------------------------------------------------------------------------------------------
// Draws frames with a graphics device's render queue: between BeginFrame and EndFrame, each
// view begins, has scene graphs and UI graphs rendered into it in draw order, and ends.  See
// docs/Rendering.md.  Called from one thread at a time.
struct XRenderer : public XObject
{
    GEM_INTERFACE_DECLARE(XRenderer, 0x2E806F8B4BE863D5);

    GEMMETHOD_(XGfxDevice *, GetDevice)() = 0;

    // Returns Gem::Result::Unavailable when a frame has begun and has yet to end.
    GEMMETHOD(BeginFrame)() = 0;

    // Begins a view of the frame.  Returns Gem::Result::Unavailable outside a frame or when a
    // view has begun and has yet to end, BadPointer when the target is nullptr, or InvalidArg,
    // leaving the frame unchanged, when the target was created without
    // GfxSurfaceFlags::RenderTarget or the rectangle holds no pixels or extends past the target.
    GEMMETHOD(BeginView)(const GfxViewDesc &view) = 0;

    // Renders the scene graph of the camera's world into the view, as the camera sees it, with
    // its aspect ratio taken from the view's rectangle.  Called on the engine's update thread.
    // Returns Gem::Result::Unavailable between views or when the camera's node is outside its
    // world's scene graph, BadPointer when pCamera is nullptr, or InvalidArg when the world was
    // created with another device, each leaving the view unchanged.
    GEMMETHOD(RenderSceneGraph)(XCamera *pCamera) = 0;

    // Renders the draw list of the UI graph's last update into the view, over what the view
    // has drawn.  Called on the engine's update thread.  Returns Gem::Result::Unavailable
    // between views, BadPointer when pGraph is nullptr, or InvalidArg when the graph was
    // created with another device, each leaving the view unchanged.
    GEMMETHOD(RenderUIGraph)(XUIGraph *pGraph) = 0;

    // Returns Gem::Result::Unavailable between views.
    GEMMETHOD(EndView)() = 0;

    // Ends the frame and hands its description to the render queue, which records it and
    // submits it to the GPU.  Returns Gem::Result::Unavailable outside a frame or when a view
    // has begun and has yet to end, or the render queue's failure, which ends the frame.
    GEMMETHOD(EndFrame)() = 0;

    // Presents the swap chain, showing what the frames drew into its back buffer.  Returns the
    // render queue's result.
    GEMMETHOD(Present)(XGfxSwapChain *pSwapChain) = 0;

    // Whether scene graphs draw their geometry as wireframe, from the next RenderSceneGraph.
    // False by default.
    GEMMETHOD_(bool, GetGeometryWireframe)() = 0;
    GEMMETHOD_(void, SetGeometryWireframe)(bool wireframe) = 0;
};


//------------------------------------------------------------------------------------------------
// The entry point of a plugin module. A plugin also has the interface of its family, such as
// XGfxBackend, which declares what the plugin creates.
struct XPlugin : public Gem::XGeneric
{
    GEM_INTERFACE_DECLARE(XPlugin, 0x2E735976F319BEB9);
};

//================================================================================================
// Event helpers - declare an event type as a struct, and handle and raise its events with the
// struct's members as the arguments.  See docs/Events.md.
//================================================================================================

//------------------------------------------------------------------------------------------------
// Collects the event type that a struct's static Describe function declares: its name, whether it
// bubbles, and each argument with the member that holds its value.
template<class TEvent>
class EventTypeBuilder
{
    struct ArgAccess
    {
        std::function<bool(const Value &, TEvent &)> Read;
        std::function<void(const TEvent &, Value &)> Write;
    };

    const char *m_Name = nullptr;
    bool m_Bubbles = false;
    std::vector<EventArgDesc> m_Args;
    std::vector<std::vector<const char *>> m_EnumValues;    // one list per argument
    std::vector<ArgAccess> m_Access;

    template<class TMember>
    EventTypeBuilder &AddArg(const char *name, ValueType type, TMember TEvent::*member,
        TMember Value::*field)
    {
        m_Args.push_back({ name, type, 0, nullptr });
        m_EnumValues.emplace_back();
        m_Access.push_back({
            [type, member, field](const Value &value, TEvent &args)
            {
                if (value.Type != type)
                    return false;
                args.*member = value.*field;
                return true;
            },
            [type, member, field](const TEvent &args, Value &value)
            {
                value.Type = type;
                value.*field = args.*member;
            } });
        return *this;
    }

    template<size_t N>
    EventTypeBuilder &AddVectorArg(const char *name, ValueType type, float (TEvent::*member)[N])
    {
        m_Args.push_back({ name, type, 0, nullptr });
        m_EnumValues.emplace_back();
        m_Access.push_back({
            [type, member](const Value &value, TEvent &args)
            {
                if (value.Type != type)
                    return false;
                for (size_t i = 0; i < N; ++i)
                    (args.*member)[i] = value.Vector[i];
                return true;
            },
            [type, member](const TEvent &args, Value &value)
            {
                value.Type = type;
                for (size_t i = 0; i < 4; ++i)
                    value.Vector[i] = i < N ? (args.*member)[i] : 0.0f;
            } });
        return *this;
    }

public:
    EventTypeBuilder &Name(const char *name) { m_Name = name; return *this; }
    EventTypeBuilder &Bubbles(bool bubbles = true) { m_Bubbles = bubbles; return *this; }

    EventTypeBuilder &Arg(const char *name, bool TEvent::*member) { return AddArg(name, ValueType::Bool, member, &Value::Bool); }
    EventTypeBuilder &Arg(const char *name, int32_t TEvent::*member) { return AddArg(name, ValueType::Int, member, &Value::Int); }
    EventTypeBuilder &Arg(const char *name, float TEvent::*member) { return AddArg(name, ValueType::Float, member, &Value::Float); }

    EventTypeBuilder &Arg(const char *name, float (TEvent::*member)[2]) { return AddVectorArg(name, ValueType::Vector2, member); }
    EventTypeBuilder &Arg(const char *name, float (TEvent::*member)[3]) { return AddVectorArg(name, ValueType::Vector3, member); }

    // type is Vector4 or Color.
    EventTypeBuilder &Arg(const char *name, float (TEvent::*member)[4], ValueType type = ValueType::Vector4)
    {
        return AddVectorArg(name, type, member);
    }

    // type is String or AssetPath.  The text a handler receives is valid during its Invoke.
    EventTypeBuilder &Arg(const char *name, const char *TEvent::*member, ValueType type = ValueType::String)
    {
        return AddArg(name, type, member, &Value::Text);
    }

    EventTypeBuilder &Arg(const char *name, NodeReference TEvent::*member) { return AddArg(name, ValueType::NodeReference, member, &Value::Node); }
    EventTypeBuilder &Arg(const char *name, XBehaviorBinding *TEvent::*member) { return AddArg(name, ValueType::BindingReference, member, &Value::pBinding); }
    EventTypeBuilder &Arg(const char *name, XObject *TEvent::*member) { return AddArg(name, ValueType::ObjectReference, member, &Value::pObject); }

    // An Enum argument held in a member of an enum type whose values are in the order of
    // valueNames, which are string literals.
    template<class TEnum> requires std::is_enum_v<TEnum>
    EventTypeBuilder &Arg(const char *name, TEnum TEvent::*member, std::initializer_list<const char *> valueNames)
    {
        m_Args.push_back({ name, ValueType::Enum, 0, nullptr });
        m_EnumValues.emplace_back(valueNames);
        std::vector<const char *> names(valueNames);
        m_Access.push_back({
            [member, names](const Value &value, TEvent &args)
            {
                if (value.Type != ValueType::Enum || !value.Text)
                    return false;
                for (size_t i = 0; i < names.size(); ++i)
                {
                    if (std::string_view(names[i]) == value.Text)
                    {
                        args.*member = static_cast<TEnum>(i);
                        return true;
                    }
                }
                return false;
            },
            [member, names](const TEvent &args, Value &value)
            {
                size_t index = static_cast<size_t>(args.*member);
                value.Type = ValueType::Enum;
                value.Text = index < names.size() ? names[index] : nullptr;
            } });
        return *this;
    }

    // Points each Enum argument's desc at its value names.  Called once Describe returns.
    void Finish()
    {
        for (size_t i = 0; i < m_Args.size(); ++i)
        {
            m_Args[i].EnumValueCount = static_cast<uint32_t>(m_EnumValues[i].size());
            m_Args[i].pEnumValues = m_EnumValues[i].empty() ? nullptr : m_EnumValues[i].data();
        }
    }

    // The desc of the declared type, valid while the builder exists.
    EventTypeDesc GetDesc() const
    {
        return { m_Name, m_Bubbles, static_cast<uint32_t>(m_Args.size()), m_Args.data() };
    }

    const char *GetName() const { return m_Name; }
    uint32_t GetArgCount() const { return static_cast<uint32_t>(m_Args.size()); }

    // Copies an event's arguments into args.  Returns false when they do not match the type.
    bool ReadArgs(const Event &event, TEvent &args) const
    {
        if (event.ArgCount != m_Access.size())
            return false;
        for (size_t i = 0; i < m_Access.size(); ++i)
        {
            if (!m_Access[i].Read(event.pArgs[i], args))
                return false;
        }
        return true;
    }

    // Writes args as the event's arguments, in pValues, which holds GetArgCount() values.
    void WriteArgs(const TEvent &args, Value *pValues) const
    {
        for (size_t i = 0; i < m_Access.size(); ++i)
            m_Access[i].Write(args, pValues[i]);
    }
};

namespace Detail
{
    // The event type TEvent::Describe declares, built once per module.
    template<class TEvent>
    const EventTypeBuilder<TEvent> &GetEventType()
    {
        static const EventTypeBuilder<TEvent> type = []
        {
            EventTypeBuilder<TEvent> builder;
            TEvent::Describe(builder);
            builder.Finish();
            return builder;
        }();
        return type;
    }

    // Finds the id of TEvent's event type in the engine of pSource, and pSource's XEventSource.
    template<class TEvent>
    Gem::Result FindEventSource(Gem::XGeneric *pSource, XEventSource **ppSource, EventTypeId *pId)
    {
        if (!pSource)
            return Gem::Result::BadPointer;
        Gem::Result result = pSource->QueryInterface(ppSource);
        if (Gem::Failed(result))
            return result;
        result = (*ppSource)->GetEngine()->FindEventType(GetEventType<TEvent>().GetName(), pId);
        if (Gem::Failed(result))
        {
            (*ppSource)->Release();
            *ppSource = nullptr;
        }
        return result;
    }

    // A handler that calls a function with the event, its state, and its arguments as a TEvent.
    // Built in the module that adds it, so the function is created, called, and destroyed there.
    template<class TEvent, class TFunction>
    class TFunctionEventHandler : public Gem::TGeneric<XEventHandler>
    {
        TFunction m_Function;

    public:
        BEGIN_GEM_INTERFACE_MAP()
            GEM_INTERFACE_ENTRY(XEventHandler)
        END_GEM_INTERFACE_MAP()

        explicit TFunctionEventHandler(const TFunction &function) : m_Function(function) {}

        void Initialize() {}

        GEMMETHOD_(void, Invoke)(const Event &event, EventState &state) final
        {
            TEvent args{};
            if (GetEventType<TEvent>().ReadArgs(event, args))
                m_Function(event, state, static_cast<const TEvent &>(args));
        }

        GEMMETHOD_(bool, IsExpired)() final { return false; }
    };
}

//------------------------------------------------------------------------------------------------
// Registers the event type TEvent::Describe declares with pEngine.  pId receives its id.
template<class TEvent>
Gem::Result RegisterEventType(XEngine *pEngine, EventTypeId *pId = nullptr)
{
    if (!pEngine)
        return Gem::Result::BadPointer;
    try
    {
        return pEngine->RegisterEventType(Detail::GetEventType<TEvent>().GetDesc(), pId);
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
}

//------------------------------------------------------------------------------------------------
// Adds handler, a function called as handler(const Event &, EventState &, const TEvent &), to
// pSource, which is any Canvas object that is an event source, for TEvent's event type.  Returns
// Gem::Result::NoInterface when pSource is not an event source, and Gem::Result::NotFound when
// TEvent's type is not registered with pSource's engine.  ppHandler receives the handler, for a
// caller that removes it later.  The handler never expires.
template<class TEvent, class TFunction>
Gem::Result AddHandler(Gem::XGeneric *pSource, TFunction &&handler,
    XEventHandler **ppHandler = nullptr, EventPhase phase = EventPhase::Bubble)
{
    if (ppHandler)
        *ppHandler = nullptr;
    try
    {
        Gem::TGemPtr<XEventSource> pEventSource;
        EventTypeId id = 0;
        Gem::Result result = Detail::FindEventSource<TEvent>(pSource, &pEventSource, &id);
        if (Gem::Failed(result))
            return result;

        using THandler = Detail::TFunctionEventHandler<TEvent, std::decay_t<TFunction>>;
        Gem::TGemPtr<XEventHandler> pHandler = new Gem::TGenericImpl<THandler>(handler);
        result = pEventSource->AddHandler(id, pHandler, phase);
        if (Gem::Succeeded(result) && ppHandler)
            *ppHandler = pHandler.Detach();
        return result;
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
}

//------------------------------------------------------------------------------------------------
// Raises TEvent's event type from pSource, with the members of args as the arguments.
template<class TEvent>
Gem::Result RaiseEvent(Gem::XGeneric *pSource, const TEvent &args)
{
    try
    {
        Gem::TGemPtr<XEventSource> pEventSource;
        EventTypeId id = 0;
        Gem::Result result = Detail::FindEventSource<TEvent>(pSource, &pEventSource, &id);
        if (Gem::Failed(result))
            return result;

        const EventTypeBuilder<TEvent> &type = Detail::GetEventType<TEvent>();
        std::vector<Value> values(type.GetArgCount());
        type.WriteArgs(args, values.data());
        return pEventSource->RaiseEvent(id, type.GetArgCount(), values.data());
    }
    catch (const std::bad_alloc &)
    {
        return Gem::Result::OutOfMemory;
    }
}

//------------------------------------------------------------------------------------------------
// Scene graph events (see the Scene Graph Events section of the CanvasCore spec)

// A world object is due for removal.  Object is the world object.
struct ParentRemovedEvent
{
    XObject *Object = nullptr;

    static void Describe(EventTypeBuilder<ParentRemovedEvent> &type)
    {
        type.Name("ParentRemoved")
            .Arg("Object", &ParentRemovedEvent::Object);
    }
};

// A queued world object is about to be deleted.  Object is the world object.
struct ObjectRemovedEvent
{
    XObject *Object = nullptr;

    static void Describe(EventTypeBuilder<ObjectRemovedEvent> &type)
    {
        type.Name("ObjectRemoved")
            .Arg("Object", &ObjectRemovedEvent::Object);
    }
};

//------------------------------------------------------------------------------------------------
// UI node events (see the Events section of the CanvasUI spec)

// A UI node queued by XUINode::Remove is about to be deleted.  Raised on the node, and bubbles.
struct RemovedEvent
{
    static void Describe(EventTypeBuilder<RemovedEvent> &type)
    {
        type.Name("Removed")
            .Bubbles();
    }
};

//------------------------------------------------------------------------------------------------
// Helper classes
class CFunctionSentinel
{
    LogLevel m_DefaultLogLevel;
    XLogger *m_pLogger = nullptr;
    const char *m_FunctionName;
    Gem::Result m_Result = Gem::Result::Success;

    void LogWithLevel(LogLevel level, const char * format, ...) const
    {
        if (m_pLogger)
        {
            va_list args;
            va_start(args, format);
            m_pLogger->Log(level, format, args);
            va_end(args);
        }
    }

public:
    CFunctionSentinel(const char *FunctionName, XLogger *pLogger, LogLevel DefaultLogLevel = LogLevel::Info) :
        m_pLogger(pLogger),
        m_FunctionName(FunctionName),
        m_DefaultLogLevel(DefaultLogLevel)
    {
        if (pLogger)
        {
            LogWithLevel(m_DefaultLogLevel, "Begin: %s", m_FunctionName);
        }
    }

    void ReportMessage(LogLevel logLevel, const char *Format, ...) const
    {
        if (m_pLogger)
        {
            va_list args;
            va_start(args, Format);
            m_pLogger->Log(logLevel, Format, args);
            va_end(args);
        }
    }

    ~CFunctionSentinel()
    {
        if (m_pLogger) {
            LogLevel level = Gem::Failed(m_Result) ? LogLevel::Error : m_DefaultLogLevel;
            LogWithLevel(level, "%s: %s", GemResultString(m_Result), m_FunctionName);
        }
    }

    void SetResultCode(Gem::Result Result) { m_Result = Result; }
};

}

using FnCreateCanvasPlugin = Gem::Result (*)(Canvas::XPlugin**);



