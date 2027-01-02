// CanvasHandBuiltWorld.cpp
//
// A world built entirely from public Canvas API calls, with the kinds of content a package
// holds, so that a loader built on the same calls can load the same world from a package.
//
// Controls:
//   Right mouse button: hold to control the camera (hides the cursor)
//   WASD / Space-Ctrl : move, while the right mouse button is held
//   Mouse             : look, while the right mouse button is held
//   C                 : switch the village's view among the free camera and the models' cameras
//   N                 : switch the village between day and night
//   Tab               : switch between the village and the night world
//   Alt+Enter         : toggle borderless fullscreen
//   Esc               : exit

#include "pch.h"
#include "QLogAdapter.h"
#include "MeshBuilder.h"
#include "TextureBuilder.h"
#include "TokenParser.h"
#include "InCommand.h"

#include <conio.h>

// D3D12 Agility SDK exports: the D3D12 runtime loads D3D12Core.dll from D3D12SDKPath when its
// SDK version matches D3D12SDKVersion.
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = CANVAS_D3D12_SDK_VERSION; }
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }

using Canvas::Platform::Key;
using Canvas::Platform::MouseButton;

namespace
{

// A debug build runs with the graphics debug layer unless --gfx-validation says otherwise
#if defined(_DEBUG)
constexpr const char *kDefaultGfxValidation = "debug-layer";
#else
constexpr const char *kDefaultGfxValidation = "off";
#endif

constexpr const char *kAppName = "CanvasHandBuiltWorld";

using Canvas::Math::FloatMatrix4x4;
using Canvas::Math::FloatQuaternion;
using Canvas::Math::FloatVector4;

//------------------------------------------------------------------------------------------------
// Writes each log message to the debugger, a log file, and optionally a console window.
class CLogSink : public QLog::Sink
{
    std::ofstream m_LogFile;
    bool m_ConsoleOutput;

public:
    CLogSink(const std::filesystem::path &logFilePath, bool consoleOutput) :
        m_ConsoleOutput(consoleOutput)
    {
        if (!logFilePath.empty())
            m_LogFile.open(logFilePath, std::ios::out | std::ios::trunc);
    }

    void Write(const QLog::Message &message) override
    {
        std::ostringstream oss;
        oss << QLog::FormatTimestamp(message) << QLog::ToString(message.level) << ": " << message.text << '\n';
        const std::string formatted = oss.str();

        OutputDebugStringA(formatted.c_str());
        if (m_LogFile.is_open())
        {
            m_LogFile << formatted;
            m_LogFile.flush();
        }
        if (m_ConsoleOutput)
            fputs(formatted.c_str(), stdout);
    }
};

//------------------------------------------------------------------------------------------------
// A console window for live log output, for the app's lifetime.
class CConsole
{
    FILE *m_pStdout = nullptr;
    FILE *m_pStderr = nullptr;

public:
    CConsole()
    {
        AllocConsole();
        SetConsoleTitleA("CanvasHandBuiltWorld - Log");
        freopen_s(&m_pStdout, "CONOUT$", "w", stdout);
        freopen_s(&m_pStderr, "CONOUT$", "w", stderr);
    }
    ~CConsole()
    {
        if (m_pStdout) fclose(m_pStdout);
        if (m_pStderr) fclose(m_pStderr);
        FreeConsole();
    }
};

//------------------------------------------------------------------------------------------------
// The rotation that turns an object's local +X (forward) along forward, keeping its +Z toward
// worldUp.
FloatQuaternion QuaternionLookingAlong(const FloatVector4 &forward, const FloatVector4 &worldUp)
{
    FloatMatrix4x4 m = Canvas::Math::IdentityMatrix<float, 4, 4>();
    m[0] = forward.Normalize();
    Canvas::Math::ComposePointToBasisVectors(worldUp, m[0], m[1], m[2]);
    return Canvas::Math::QuaternionFromRotationMatrix(m);
}

//------------------------------------------------------------------------------------------------
// Sky

// The world-space direction through texel (x, y) of a cube face of size texels, in the
// device's face order: +X, -X, +Y, -Y, +Z, -Z.  World +Z is up.
FloatVector4 CubeTexelDirection(uint32_t face, uint32_t x, uint32_t y, uint32_t size)
{
    const float s = 2.0f * (float(x) + 0.5f) / float(size) - 1.0f;
    const float t = 2.0f * (float(y) + 0.5f) / float(size) - 1.0f;
    FloatVector4 dir;
    switch (face)
    {
    case 0:  dir = FloatVector4( 1.0f,   -t,   -s, 0.0f); break;
    case 1:  dir = FloatVector4(-1.0f,   -t,    s, 0.0f); break;
    case 2:  dir = FloatVector4(    s, 1.0f,    t, 0.0f); break;
    case 3:  dir = FloatVector4(    s,-1.0f,   -t, 0.0f); break;
    case 4:  dir = FloatVector4(    s,   -t, 1.0f, 0.0f); break;
    default: dir = FloatVector4(   -s,   -t,-1.0f, 0.0f); break;
    }
    return dir.Normalize();
}

// The direction toward the sun, which the sky draws and the sun's light shines from
FloatVector4 SunDirection()
{
    return FloatVector4(0.45f, -0.35f, 0.82f, 0.0f).Normalize();
}

// The linear colors of a sky: at its zenith, at its horizon, and of the ground below
struct SkyPalette
{
    FloatVector4 Zenith, Horizon, Ground;
};
const SkyPalette kDaySky = {
    FloatVector4(0.10f, 0.28f, 0.70f, 1.0f), FloatVector4(0.70f, 0.80f, 0.92f, 1.0f), FloatVector4(0.18f, 0.16f, 0.13f, 1.0f) };
const SkyPalette kNightSky = {
    FloatVector4(0.004f, 0.007f, 0.025f, 1.0f), FloatVector4(0.03f, 0.04f, 0.08f, 1.0f), FloatVector4(0.01f, 0.01f, 0.015f, 1.0f) };

// The sky's linear color in direction dir: its horizon fading to its zenith above, and to its
// ground below.
FloatVector4 SkyColor(const SkyPalette &sky, const FloatVector4 &dir)
{
    const FloatVector4 &zenith = sky.Zenith;
    const FloatVector4 &horizon = sky.Horizon;
    const FloatVector4 &ground = sky.Ground;
    if (dir.Z >= 0.0f)
    {
        const float t = std::sqrt(dir.Z);
        return horizon + (zenith - horizon) * t;
    }
    const float t = std::min(1.0f, -dir.Z * 8.0f);
    return horizon + (ground - horizon) * t;
}

uint8_t ToUNorm8(float value)
{
    return uint8_t(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// A hash of a texel or cell coordinate, as a number in [0, 1)
float Hash01(uint32_t x, uint32_t y, uint32_t seed)
{
    uint32_t h = x * 374761393u + y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return float(h & 0xFFFFu) / 65536.0f;
}

// Creates a size-texel cube map named name whose texel in direction dir is texel(dir), an RGBA
// color, uploads its six faces, and seals it.
template <typename TexelFn>
Gem::TGemPtr<Canvas::XGfxTexture> CreateCube(Canvas::XGfxDevice *pDevice, const char *name, uint32_t size, TexelFn texel)
{
    const Canvas::GfxTextureDesc desc = Canvas::GfxTextureDesc::TextureDescCube(
        Canvas::GfxFormat::R8G8B8A8_UNorm, size, 1, Canvas::GfxTextureFlags::ShaderResource);
    Gem::TGemPtr<Canvas::XGfxTexture> pCube;
    Gem::ThrowGemError(pDevice->CreateTexture(desc, name, &pCube));

    std::vector<uint8_t> pixels(size_t(size) * size * 4);
    for (uint32_t face = 0; face < 6; ++face)
    {
        for (uint32_t y = 0; y < size; ++y)
        {
            for (uint32_t x = 0; x < size; ++x)
            {
                const FloatVector4 color = texel(CubeTexelDirection(face, x, y, size));
                uint8_t *pTexel = &pixels[(size_t(y) * size + x) * 4];
                pTexel[0] = ToUNorm8(color.X);
                pTexel[1] = ToUNorm8(color.Y);
                pTexel[2] = ToUNorm8(color.Z);
                pTexel[3] = ToUNorm8(color.W);
            }
        }
        // A one-mip cube's subresource index is its face index
        Gem::ThrowGemError(pDevice->UploadTextureRegion(pCube, face, 0, 0, size, size, pixels.data(), size * 4));
    }
    Gem::ThrowGemError(pCube->Seal());
    return pCube;
}

// A cube map of a sky of palette sky
Gem::TGemPtr<Canvas::XGfxTexture> CreateSkyCube(Canvas::XGfxDevice *pDevice, const char *name, uint32_t size, const SkyPalette &sky)
{
    return CreateCube(pDevice, name, size, [&sky](const FloatVector4 &dir) { return SkyColor(sky, dir); });
}

// A cube map of stars for the background's stars layer: about one texel in 300 is a star, of
// a random brightness and a white, blue, or warm tint, its coverage in alpha
Gem::TGemPtr<Canvas::XGfxTexture> CreateStarsCube(Canvas::XGfxDevice *pDevice, uint32_t size)
{
    return CreateCube(pDevice, "Stars", size, [size](const FloatVector4 &dir)
    {
        const uint32_t x = uint32_t((dir.X + 1.0f) * 0.5f * float(size) * 4.0f);
        const uint32_t y = uint32_t((dir.Y + 1.0f) * 0.5f * float(size) * 4.0f);
        const uint32_t z = uint32_t((dir.Z + 1.0f) * 0.5f * float(size) * 4.0f);
        const float chance = Hash01(x ^ (z * 7919u), y, 21);
        if (chance > 1.0f / 300.0f)
            return FloatVector4(0.0f, 0.0f, 0.0f, 0.0f);
        const float brightness = 0.3f + 0.7f * Hash01(x, y ^ z, 22);
        const float tint = Hash01(y, x ^ z, 23);
        const FloatVector4 color = tint < 0.6f ? FloatVector4(1.0f, 1.0f, 1.0f, 1.0f)
            : tint < 0.8f ? FloatVector4(0.75f, 0.85f, 1.0f, 1.0f) : FloatVector4(1.0f, 0.85f, 0.65f, 1.0f);
        return FloatVector4(color.X, color.Y, color.Z, brightness);
    });
}

//------------------------------------------------------------------------------------------------
// Procedural textures.  Each is a tileable square RGBA8 image of linear color.

// Smooth noise in [0, 1) that tiles across a width x height texel image, in square cells of
// cell texels on a side
float TiledValueNoise(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t cell, uint32_t seed)
{
    const uint32_t cellsX = width / cell, cellsY = height / cell;
    const float fx = float(x) / float(cell), fy = float(y) / float(cell);
    const uint32_t x0 = uint32_t(fx) % cellsX, y0 = uint32_t(fy) % cellsY;
    const uint32_t x1 = (x0 + 1) % cellsX, y1 = (y0 + 1) % cellsY;
    const float tx = fx - std::floor(fx), ty = fy - std::floor(fy);
    const float sx = tx * tx * (3.0f - 2.0f * tx), sy = ty * ty * (3.0f - 2.0f * ty);
    const float a = Hash01(x0, y0, seed), b = Hash01(x1, y0, seed);
    const float c = Hash01(x0, y1, seed), d = Hash01(x1, y1, seed);
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
}

// Fills a size-texel image with color(x, y)
template <typename ColorFn>
std::vector<uint8_t> MakeImage(uint32_t size, ColorFn color)
{
    std::vector<uint8_t> pixels(size_t(size) * size * 4);
    for (uint32_t y = 0; y < size; ++y)
    {
        for (uint32_t x = 0; x < size; ++x)
        {
            const FloatVector4 c = color(x, y);
            uint8_t *pTexel = &pixels[(size_t(y) * size + x) * 4];
            pTexel[0] = ToUNorm8(c.X);
            pTexel[1] = ToUNorm8(c.Y);
            pTexel[2] = ToUNorm8(c.Z);
            pTexel[3] = 255;
        }
    }
    return pixels;
}

// Running bond brickwork: 64 x 16 texel bricks, each row offset by half a brick, in mortar.  A
// brick that crosses the image's edge takes one tone on both sides, so the image tiles.
std::vector<uint8_t> MakeBrickImage(uint32_t size)
{
    return MakeImage(size, [size](uint32_t x, uint32_t y)
    {
        const uint32_t row = y / 16;
        const uint32_t shifted = x + (row % 2) * 32;
        if (y % 16 < 2 || shifted % 64 < 2)
            return FloatVector4(0.55f, 0.53f, 0.50f, 1.0f) * (0.9f + 0.1f * Hash01(x, y, 1));
        const float brick = 0.75f + 0.35f * Hash01((shifted / 64) % (size / 64), row, 2);
        return FloatVector4(0.50f, 0.20f, 0.13f, 1.0f) * (brick * (0.92f + 0.08f * Hash01(x, y, 3)));
    });
}

// Overlapping roof tiles: 32 texel rows of 32 texel tiles, offset by half a tile each row, each
// darker toward its lower edge, where the row below tucks under it.  A tile that crosses the
// image's edge takes one tone on both sides, so the image tiles.
std::vector<uint8_t> MakeRoofImage(uint32_t size)
{
    return MakeImage(size, [size](uint32_t x, uint32_t y)
    {
        const uint32_t row = y / 32;
        const uint32_t shifted = x + (row % 2) * 16;
        if (shifted % 32 == 0)
            return FloatVector4(0.08f, 0.05f, 0.04f, 1.0f);
        const float tile = 0.8f + 0.3f * Hash01((shifted / 32) % (size / 32), row, 4);
        const float shade = 1.0f - 0.45f * float(y % 32) / 32.0f;
        return FloatVector4(0.36f, 0.15f, 0.10f, 1.0f) * (tile * shade);
    });
}

// Vertical planks, 32 texels wide, with grain along them
std::vector<uint8_t> MakeWoodImage(uint32_t size)
{
    return MakeImage(size, [size](uint32_t x, uint32_t y)
    {
        const uint32_t plank = x / 32;
        if (x % 32 == 0)
            return FloatVector4(0.06f, 0.04f, 0.02f, 1.0f);
        const float grain = TiledValueNoise(x * 8, y, size * 8, size, 32, 5 + plank);
        const float tone = 0.8f + 0.25f * Hash01(plank, 0, 6);
        return FloatVector4(0.40f, 0.26f, 0.14f, 1.0f) * (tone * (0.8f + 0.3f * grain));
    });
}

// Grass: green blades of noise over broad patches of lighter and darker turf
std::vector<uint8_t> MakeGrassImage(uint32_t size)
{
    return MakeImage(size, [size](uint32_t x, uint32_t y)
    {
        const float patches = TiledValueNoise(x, y, size, size, 64, 7);
        const float blades = Hash01(x, y, 8);
        const FloatVector4 dry(0.30f, 0.34f, 0.12f, 1.0f), lush(0.12f, 0.32f, 0.08f, 1.0f);
        return (dry + (lush - dry) * patches) * (0.75f + 0.4f * blades);
    });
}

//------------------------------------------------------------------------------------------------
// The village's materials and the textures they sample.  Each door paint tints the wood.
struct VillageMaterials
{
    Gem::TGemPtr<Canvas::XGfxTexture> pBrickTexture, pRoofTexture, pWoodTexture, pGrassTexture;
    Gem::TGemPtr<Canvas::XGfxMaterial> pBrick, pRoof, pWood, pGlass, pGrass, pIron, pPlaster, pCloth;
    Gem::TGemPtr<Canvas::XGfxMaterial> pStem, pBloom;
    Gem::TGemPtr<Canvas::XGfxMaterial> pDoorPaints[3], pBloomPaints[3];
};

Gem::TGemPtr<Canvas::XGfxMaterial> CreateMaterial(Canvas::XGfxDevice *pDevice, const char *name,
    Canvas::XGfxTexture *pAlbedo, const FloatVector4 &baseColor, float roughness)
{
    Gem::TGemPtr<Canvas::XGfxMaterial> pMaterial;
    Gem::ThrowGemError(pDevice->CreateMaterial(name, &pMaterial));
    if (pAlbedo)
        Gem::ThrowGemError(pMaterial->SetTexture(Canvas::MaterialLayerRole::Albedo, pAlbedo));
    pMaterial->SetBaseColorFactor(baseColor);
    pMaterial->SetRoughMetalAOFactor(FloatVector4(roughness, 0.0f, 1.0f, 0.0f));
    return pMaterial;
}

VillageMaterials CreateVillageMaterials(Canvas::XGfxDevice *pDevice)
{
    constexpr uint32_t kSize = 256;
    const FloatVector4 white(1.0f, 1.0f, 1.0f, 1.0f);
    VillageMaterials m;
    m.pBrickTexture = Samples::CreateSealedTexture2D(pDevice, "Brick", kSize, MakeBrickImage(kSize));
    m.pRoofTexture = Samples::CreateSealedTexture2D(pDevice, "Roof", kSize, MakeRoofImage(kSize));
    m.pWoodTexture = Samples::CreateSealedTexture2D(pDevice, "Wood", kSize, MakeWoodImage(kSize));
    m.pGrassTexture = Samples::CreateSealedTexture2D(pDevice, "Grass", kSize, MakeGrassImage(kSize));
    m.pBrick = CreateMaterial(pDevice, "Brick", m.pBrickTexture, white, 0.9f);
    m.pRoof = CreateMaterial(pDevice, "Roof", m.pRoofTexture, white, 0.7f);
    m.pWood = CreateMaterial(pDevice, "Wood", m.pWoodTexture, white, 0.8f);
    m.pGlass = CreateMaterial(pDevice, "Glass", nullptr, FloatVector4(0.95f, 0.80f, 0.45f, 1.0f), 0.1f);
    m.pGrass = CreateMaterial(pDevice, "Grass", m.pGrassTexture, white, 1.0f);
    m.pIron = CreateMaterial(pDevice, "Iron", nullptr, FloatVector4(0.08f, 0.08f, 0.09f, 1.0f), 0.4f);
    m.pPlaster = CreateMaterial(pDevice, "Plaster", nullptr, FloatVector4(0.85f, 0.82f, 0.75f, 1.0f), 0.95f);
    m.pCloth = CreateMaterial(pDevice, "Cloth", nullptr, FloatVector4(0.65f, 0.08f, 0.10f, 1.0f), 0.9f);
    m.pStem = CreateMaterial(pDevice, "Stem", nullptr, FloatVector4(0.15f, 0.45f, 0.12f, 1.0f), 0.8f);
    m.pBloom = CreateMaterial(pDevice, "Bloom", nullptr, FloatVector4(0.95f, 0.80f, 0.15f, 1.0f), 0.7f);
    m.pBloomPaints[0] = CreateMaterial(pDevice, "PinkBloom", nullptr, FloatVector4(0.90f, 0.35f, 0.60f, 1.0f), 0.7f);
    m.pBloomPaints[1] = CreateMaterial(pDevice, "VioletBloom", nullptr, FloatVector4(0.55f, 0.30f, 0.85f, 1.0f), 0.7f);
    m.pBloomPaints[2] = CreateMaterial(pDevice, "WhiteBloom", nullptr, FloatVector4(0.95f, 0.95f, 0.90f, 1.0f), 0.7f);
    m.pDoorPaints[0] = CreateMaterial(pDevice, "RedDoor", m.pWoodTexture, FloatVector4(0.75f, 0.15f, 0.12f, 1.0f), 0.5f);
    m.pDoorPaints[1] = CreateMaterial(pDevice, "GreenDoor", m.pWoodTexture, FloatVector4(0.15f, 0.45f, 0.25f, 1.0f), 0.5f);
    m.pDoorPaints[2] = CreateMaterial(pDevice, "BlueDoor", m.pWoodTexture, FloatVector4(0.20f, 0.30f, 0.70f, 1.0f), 0.5f);
    return m;
}

//------------------------------------------------------------------------------------------------
// The groups of the house's Walls mesh
constexpr uint32_t kWallsBrickGroup = 0;
constexpr uint32_t kWallsDoorGroup = 1;
constexpr uint32_t kWallsWindowsGroup = 2;

// The house model, in meters, its origin on the ground at the center of its footprint, its front
// door facing +X: brick walls 6 deep, 8 wide, and 3 high, with a door and windows; a tiled gable
// roof whose ridge runs along Y at 5 m; a chimney on the roof; a light over the door; a spot on
// the ground, beside the path to the door, for a lamp post; and a camera on the path, looking
// back at the door.
//
// Nodes: House (root), Walls, Roof, Chimney (on Roof), DoorLight, LampSpot, PorchCamera
Gem::TGemPtr<Canvas::XModel> CreateHouseModel(Canvas::XEngine *pEngine, Canvas::XGfxDevice *pDevice, const VillageMaterials &m)
{
    using Canvas::Math::FloatVector2;
    auto P = [](float x, float y, float z) { return FloatVector4(x, y, z, 1.0f); };
    auto D = [](float x, float y, float z) { return FloatVector4(x, y, z, 0.0f); };

    // Walls: the box, its gable ends, the door, and windows just proud of the brick
    Samples::MeshBuilder brick, door, windows;
    brick.AddBox(P(-3.0f, -4.0f, 0.0f), P(3.0f, 4.0f, 3.0f), 0.5f);
    brick.AddTriangle(P(3.0f, 4.0f, 3.0f), P(-3.0f, 4.0f, 3.0f), P(0.0f, 4.0f, 5.0f),
        FloatVector2(0.0f, 1.0f), FloatVector2(3.0f, 1.0f), FloatVector2(1.5f, 0.0f));
    brick.AddTriangle(P(-3.0f, -4.0f, 3.0f), P(3.0f, -4.0f, 3.0f), P(0.0f, -4.0f, 5.0f),
        FloatVector2(0.0f, 1.0f), FloatVector2(3.0f, 1.0f), FloatVector2(1.5f, 0.0f));
    constexpr float kProud = 0.02f;
    door.AddQuad(P(3.0f + kProud, -0.6f, 0.0f), D(0.0f, 1.2f, 0.0f), D(0.0f, 0.0f, 2.1f), FloatVector2(1.2f, 2.1f));
    for (float c : { -2.2f, 2.2f })
    {
        windows.AddQuad(P(3.0f + kProud, c - 0.6f, 1.0f), D(0.0f, 1.2f, 0.0f), D(0.0f, 0.0f, 1.1f), FloatVector2(1.0f, 1.0f));
        windows.AddQuad(P(-3.0f - kProud, c + 0.6f, 1.0f), D(0.0f, -1.2f, 0.0f), D(0.0f, 0.0f, 1.1f), FloatVector2(1.0f, 1.0f));
    }
    for (float c : { -1.5f, 1.5f })
    {
        windows.AddQuad(P(c + 0.6f, 4.0f + kProud, 1.0f), D(-1.2f, 0.0f, 0.0f), D(0.0f, 0.0f, 1.1f), FloatVector2(1.0f, 1.0f));
        windows.AddQuad(P(c - 0.6f, -4.0f - kProud, 1.0f), D(1.2f, 0.0f, 0.0f), D(0.0f, 0.0f, 1.1f), FloatVector2(1.0f, 1.0f));
    }

    // Roof: two tiled slopes from eaves that overhang the walls to the ridge, with wooden
    // boards under them
    Samples::MeshBuilder tiles, boards;
    const FloatVector4 along(0.0f, 8.6f, 0.0f, 0.0f);
    const FloatVector4 upFront(-3.4f, 0.0f, 2.2f, 0.0f), upBack(3.4f, 0.0f, 2.2f, 0.0f);
    const float slope = 4.05f;
    tiles.AddQuad(P(3.4f, -4.3f, 2.8f), along, upFront, FloatVector2(8.6f, slope) * 0.5f);
    tiles.AddQuad(P(-3.4f, 4.3f, 2.8f), -along, upBack, FloatVector2(8.6f, slope) * 0.5f);
    boards.AddQuad(P(3.4f, -4.3f, 2.8f), upFront, along, FloatVector2(slope, 8.6f));
    boards.AddQuad(P(-3.4f, 4.3f, 2.8f), upBack, -along, FloatVector2(slope, 8.6f));

    // Chimney: a brick stack whose base sits below the roof it rises through
    Samples::MeshBuilder chimney;
    chimney.AddBox(P(-0.4f, -0.4f, 0.0f), P(0.4f, 0.4f, 2.2f), 0.5f);

    Canvas::MeshDataGroupDesc wallGroups[3];
    wallGroups[kWallsBrickGroup] = brick.Group(m.pBrick);
    wallGroups[kWallsDoorGroup] = door.Group(m.pWood);
    wallGroups[kWallsWindowsGroup] = windows.Group(m.pGlass);
    const Canvas::MeshDataGroupDesc roofGroups[] = { tiles.Group(m.pRoof), boards.Group(m.pWood) };
    const Canvas::MeshDataGroupDesc chimneyGroups[] = { chimney.Group(m.pBrick) };
    auto CreateMesh = [pDevice](const Canvas::MeshDataGroupDesc *pGroups, uint32_t count, const char *name)
    {
        Canvas::MeshDataDesc desc;
        desc.pGroups = pGroups;
        desc.GroupCount = count;
        Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
        Gem::ThrowGemError(pDevice->CreateMeshData(desc, name, &pMesh));
        return pMesh;
    };
    const Gem::TGemPtr<Canvas::XGfxMeshData> meshData[] = {
        CreateMesh(wallGroups, 3, "HouseWalls"),
        CreateMesh(roofGroups, 2, "HouseRoof"),
        CreateMesh(chimneyGroups, 1, "HouseChimney"),
    };

    // The model's tables
    Canvas::ModelNodeDesc nodes[7];
    nodes[0].Name = "House";
    nodes[1].Name = "Walls";
    nodes[1].ParentIndex = 0;
    nodes[2].Name = "Roof";
    nodes[2].ParentIndex = 0;
    nodes[3].Name = "Chimney";
    nodes[3].ParentIndex = 2;
    nodes[3].LocalTransform.Translation = P(1.2f, 2.5f, 3.6f);
    nodes[4].Name = "DoorLight";
    nodes[4].ParentIndex = 0;
    nodes[4].LocalTransform.Translation = P(3.4f, 0.0f, 2.5f);
    nodes[5].Name = "LampSpot";
    nodes[5].ParentIndex = 0;
    nodes[5].LocalTransform.Translation = P(5.5f, 1.5f, 0.0f);
    nodes[6].Name = "PorchCamera";
    nodes[6].ParentIndex = 0;
    nodes[6].LocalTransform.Translation = P(10.0f, -4.0f, 1.7f);
    nodes[6].LocalTransform.Rotation = QuaternionLookingAlong(D(-7.0f, 4.0f, -0.4f), D(0.0f, 0.0f, 1.0f));

    Canvas::ModelMeshDesc meshes[3];
    const char *meshNames[] = { "Walls", "Roof", "Chimney" };
    for (uint32_t i = 0; i < 3; ++i)
    {
        meshes[i].Name = meshNames[i];
        meshes[i].NodeIndex = i + 1;
        meshes[i].MeshDataIndex = i;
    }

    Canvas::ModelLightDesc light;
    light.Name = "DoorLight";
    light.NodeIndex = 4;
    light.Light.Type = Canvas::LightType::Point;
    light.Light.Color = FloatVector4(1.0f, 0.75f, 0.45f, 1.0f);
    light.Light.Intensity = 4.0f;
    light.Light.Range = 8.0f;
    light.Light.AttenuationQuadratic = 1.0f / (0.25f * 8.0f * 8.0f);

    Canvas::ModelCameraDesc camera;
    camera.Name = "PorchCamera";
    camera.NodeIndex = 6;
    camera.Camera.FarClip = 500.0f;

    Canvas::XGfxMeshData *ppMeshData[] = { meshData[0], meshData[1], meshData[2] };
    Canvas::XGfxMaterial *ppMaterials[] = { m.pBrick, m.pRoof, m.pWood, m.pGlass };
    Canvas::XGfxTexture *ppTextures[] = { m.pBrickTexture, m.pRoofTexture, m.pWoodTexture };
    Canvas::ModelDesc desc;
    desc.MeshDataCount = 3;
    desc.ppMeshData = ppMeshData;
    desc.MaterialCount = 4;
    desc.ppMaterials = ppMaterials;
    desc.TextureCount = 3;
    desc.ppTextures = ppTextures;
    desc.NodeCount = 7;
    desc.pNodes = nodes;
    desc.MeshCount = 3;
    desc.pMeshes = meshes;
    desc.CameraCount = 1;
    desc.pCameras = &camera;
    desc.LightCount = 1;
    desc.pLights = &light;

    Gem::TGemPtr<Canvas::XModel> pModel;
    Gem::ThrowGemError(pEngine->GetAssetLibrary()->CreateModel(desc, "House", &pModel));
    return pModel;
}

// The lamp post model, in meters, its origin at the foot of the post: an iron post 3 m high on a
// base, with a glass lantern under an iron cap at its top, and the lantern's light.
//
// Nodes: LampPost (root), Post, Lantern
Gem::TGemPtr<Canvas::XModel> CreateLampPostModel(Canvas::XEngine *pEngine, Canvas::XGfxDevice *pDevice, const VillageMaterials &m)
{
    auto P = [](float x, float y, float z) { return FloatVector4(x, y, z, 1.0f); };

    Samples::MeshBuilder iron, glass;
    iron.AddBox(P(-0.15f, -0.15f, 0.0f), P(0.15f, 0.15f, 0.3f), 1.0f);
    iron.AddBox(P(-0.05f, -0.05f, 0.3f), P(0.05f, 0.05f, 3.0f), 1.0f);
    iron.AddBox(P(-0.25f, -0.25f, 3.45f), P(0.25f, 0.25f, 3.53f), 1.0f);
    glass.AddBox(P(-0.18f, -0.18f, 3.0f), P(0.18f, 0.18f, 3.45f), 1.0f);

    const Canvas::MeshDataGroupDesc groups[] = { iron.Group(m.pIron), glass.Group(m.pGlass) };
    Canvas::MeshDataDesc meshDesc;
    meshDesc.pGroups = groups;
    meshDesc.GroupCount = 2;
    Gem::TGemPtr<Canvas::XGfxMeshData> pMeshData;
    Gem::ThrowGemError(pDevice->CreateMeshData(meshDesc, "LampPost", &pMeshData));

    Canvas::ModelNodeDesc nodes[3];
    nodes[0].Name = "LampPost";
    nodes[1].Name = "Post";
    nodes[1].ParentIndex = 0;
    nodes[2].Name = "Lantern";
    nodes[2].ParentIndex = 0;
    nodes[2].LocalTransform.Translation = P(0.0f, 0.0f, 3.2f);

    Canvas::ModelMeshDesc mesh;
    mesh.Name = "Post";
    mesh.NodeIndex = 1;
    mesh.MeshDataIndex = 0;

    Canvas::ModelLightDesc light;
    light.Name = "Lantern";
    light.NodeIndex = 2;
    light.Light.Type = Canvas::LightType::Point;
    light.Light.Color = FloatVector4(1.0f, 0.8f, 0.5f, 1.0f);
    light.Light.Intensity = 3.0f;
    light.Light.Range = 10.0f;
    light.Light.AttenuationQuadratic = 1.0f / (0.25f * 10.0f * 10.0f);

    Canvas::XGfxMeshData *ppMeshData[] = { pMeshData };
    Canvas::XGfxMaterial *ppMaterials[] = { m.pIron, m.pGlass };
    Canvas::ModelDesc desc;
    desc.MeshDataCount = 1;
    desc.ppMeshData = ppMeshData;
    desc.MaterialCount = 2;
    desc.ppMaterials = ppMaterials;
    desc.NodeCount = 3;
    desc.pNodes = nodes;
    desc.MeshCount = 1;
    desc.pMeshes = &mesh;
    desc.LightCount = 1;
    desc.pLights = &light;

    Gem::TGemPtr<Canvas::XModel> pModel;
    Gem::ThrowGemError(pEngine->GetAssetLibrary()->CreateModel(desc, "LampPost", &pModel));
    return pModel;
}

// The windmill model, in meters, its origin on the ground at the center of its tower, its sails
// facing +X: a plaster tower 10 m high under a wooden cap, and a rotor at the front of the cap
// with four wooden sails, which the looping clip "Turn" turns about +X once every 8 seconds; and
// a camera on top of the cap, looking over the sails.
//
// Nodes: Windmill (root), Tower, Rotor, GalleryCamera
Gem::TGemPtr<Canvas::XModel> CreateWindmillModel(Canvas::XEngine *pEngine, Canvas::XGfxDevice *pDevice, const VillageMaterials &m)
{
    auto P = [](float x, float y, float z) { return FloatVector4(x, y, z, 1.0f); };

    Samples::MeshBuilder plaster, cap;
    plaster.AddBox(P(-1.5f, -1.5f, 0.0f), P(1.5f, 1.5f, 10.0f), 0.5f);
    cap.AddBox(P(-1.8f, -1.8f, 10.0f), P(1.8f, 1.8f, 11.0f), 0.5f);

    // The sails, in the rotor's space: a hub, and four sails in its YZ plane, each 6 m long
    Samples::MeshBuilder sails;
    sails.AddBox(P(0.0f, -0.35f, -0.35f), P(0.5f, 0.35f, 0.35f), 1.0f);
    sails.AddBox(P(0.2f, -0.3f, 0.35f), P(0.3f, 0.3f, 6.0f), 0.5f);
    sails.AddBox(P(0.2f, -0.3f, -6.0f), P(0.3f, 0.3f, -0.35f), 0.5f);
    sails.AddBox(P(0.2f, 0.35f, -0.3f), P(0.3f, 6.0f, 0.3f), 0.5f);
    sails.AddBox(P(0.2f, -6.0f, -0.3f), P(0.3f, -0.35f, 0.3f), 0.5f);

    const Canvas::MeshDataGroupDesc towerGroups[] = { plaster.Group(m.pPlaster), cap.Group(m.pWood) };
    const Canvas::MeshDataGroupDesc sailGroups[] = { sails.Group(m.pWood) };
    auto CreateMesh = [pDevice](const Canvas::MeshDataGroupDesc *pGroups, uint32_t count, const char *name)
    {
        Canvas::MeshDataDesc desc;
        desc.pGroups = pGroups;
        desc.GroupCount = count;
        Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
        Gem::ThrowGemError(pDevice->CreateMeshData(desc, name, &pMesh));
        return pMesh;
    };
    const Gem::TGemPtr<Canvas::XGfxMeshData> meshData[] = {
        CreateMesh(towerGroups, 2, "WindmillTower"),
        CreateMesh(sailGroups, 1, "WindmillSails"),
    };

    Canvas::ModelNodeDesc nodes[4];
    nodes[0].Name = "Windmill";
    nodes[1].Name = "Tower";
    nodes[1].ParentIndex = 0;
    nodes[2].Name = "Rotor";
    nodes[2].ParentIndex = 0;
    nodes[2].LocalTransform.Translation = P(1.8f, 0.0f, 9.0f);
    nodes[3].Name = "GalleryCamera";
    nodes[3].ParentIndex = 0;
    nodes[3].LocalTransform.Translation = P(0.0f, 0.0f, 11.8f);
    nodes[3].LocalTransform.Rotation = QuaternionLookingAlong(FloatVector4(1.0f, 0.0f, -0.25f, 0.0f), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));

    Canvas::ModelCameraDesc camera;
    camera.Name = "GalleryCamera";
    camera.NodeIndex = 3;
    camera.Camera.FarClip = 500.0f;

    Canvas::ModelMeshDesc meshes[2];
    meshes[0].Name = "Tower";
    meshes[0].NodeIndex = 1;
    meshes[0].MeshDataIndex = 0;
    meshes[1].Name = "Sails";
    meshes[1].NodeIndex = 2;
    meshes[1].MeshDataIndex = 1;

    // The rotor turns about +X through keys a quarter turn apart, so each segment's spherical
    // interpolation turns the short way, forward
    Canvas::AnimationTargetDesc target;
    target.Type = Canvas::AnimationTargetType::NodeRotation;
    target.Index = 2;
    constexpr uint32_t kKeys = 5;
    constexpr float kPeriod = 8.0f;
    float times[kKeys];
    float rotations[kKeys * 4];
    for (uint32_t k = 0; k < kKeys; ++k)
    {
        const float half = 0.5f * float(Canvas::Math::Pi) * 0.5f * float(k);
        times[k] = kPeriod * float(k) / float(kKeys - 1);
        rotations[k * 4 + 0] = std::sin(half);
        rotations[k * 4 + 1] = 0.0f;
        rotations[k * 4 + 2] = 0.0f;
        rotations[k * 4 + 3] = std::cos(half);
    }
    Canvas::AnimationTrackDesc track;
    track.ValueType = Canvas::AnimationValueType::Quaternion;
    track.pTimes = times;
    track.pValues = rotations;
    track.KeyCount = kKeys;
    const uint32_t trackTarget = 0;
    Canvas::AnimationClipDesc clip;
    clip.Name = "Turn";
    clip.Duration = kPeriod;
    clip.pTracks = &track;
    clip.pTrackTargets = &trackTarget;
    clip.TrackCount = 1;

    Canvas::XGfxMeshData *ppMeshData[] = { meshData[0], meshData[1] };
    Canvas::XGfxMaterial *ppMaterials[] = { m.pPlaster, m.pWood };
    Canvas::XGfxTexture *ppTextures[] = { m.pWoodTexture };
    Canvas::ModelDesc desc;
    desc.MeshDataCount = 2;
    desc.ppMeshData = ppMeshData;
    desc.MaterialCount = 2;
    desc.ppMaterials = ppMaterials;
    desc.TextureCount = 1;
    desc.ppTextures = ppTextures;
    desc.NodeCount = 4;
    desc.pNodes = nodes;
    desc.MeshCount = 2;
    desc.pMeshes = meshes;
    desc.CameraCount = 1;
    desc.pCameras = &camera;
    desc.AnimationTargetCount = 1;
    desc.pAnimationTargets = &target;
    desc.AnimationClipCount = 1;
    desc.pAnimationClips = &clip;

    Gem::TGemPtr<Canvas::XModel> pModel;
    Gem::ThrowGemError(pEngine->GetAssetLibrary()->CreateModel(desc, "Windmill", &pModel));
    return pModel;
}

// The banner model, in meters, its origin at the foot of its pole, its cloth facing +X: an iron
// pole 6.3 m high with an arm along +Y at 6 m, and a cloth 1.6 m wide and 3 m long hanging from
// the arm, skinned to a chain of three bones 1 m apart, which the looping clip "Sway" swings.
//
// Nodes: Banner (root), Pole, Bone0 (the arm's hanger), Bone1 (on Bone0), Bone2 (on Bone1),
// Cloth
Gem::TGemPtr<Canvas::XModel> CreateBannerModel(Canvas::XEngine *pEngine, Canvas::XGfxDevice *pDevice, const VillageMaterials &m)
{
    using Canvas::Math::FloatVector2;
    auto P = [](float x, float y, float z) { return FloatVector4(x, y, z, 1.0f); };
    auto D = [](float x, float y, float z) { return FloatVector4(x, y, z, 0.0f); };
    constexpr float kTop = 6.0f, kLength = 3.0f, kBoneSpacing = 1.0f;
    constexpr uint32_t kBones = 3, kRows = 12;

    Samples::MeshBuilder iron;
    iron.AddBox(P(-0.06f, -0.06f, 0.0f), P(0.06f, 0.06f, kTop + 0.3f), 1.0f);
    iron.AddBox(P(-0.04f, 0.06f, kTop), P(0.04f, 2.0f, kTop + 0.08f), 1.0f);

    // The cloth, in rows front and back, each vertex skinned to the two bones nearest its
    // height: Bone0 alone at the top, Bone2 alone from Bone2 down
    Samples::MeshBuilder cloth;
    const float rowHeight = kLength / float(kRows);
    for (uint32_t r = 0; r < kRows; ++r)
    {
        const float bottom = kTop - rowHeight * float(r + 1);
        cloth.AddQuad(P(0.01f, 0.2f, bottom), D(0.0f, 1.6f, 0.0f), D(0.0f, 0.0f, rowHeight), FloatVector2(1.0f, 1.0f));
        cloth.AddQuad(P(-0.01f, 1.8f, bottom), D(0.0f, -1.6f, 0.0f), D(0.0f, 0.0f, rowHeight), FloatVector2(1.0f, 1.0f));
    }
    std::vector<Canvas::Math::UIntVector4> boneIndices;
    std::vector<FloatVector4> boneWeights;
    for (const FloatVector4 &position : cloth.Positions)
    {
        const float s = std::clamp((kTop - position.Z) / kBoneSpacing, 0.0f, float(kBones - 1));
        const uint32_t bone = std::min(uint32_t(s), kBones - 2);
        const float f = s - float(bone);
        boneIndices.push_back(Canvas::Math::UIntVector4(bone, bone + 1, 0, 0));
        boneWeights.push_back(FloatVector4(1.0f - f, f, 0.0f, 0.0f));
    }
    Canvas::MeshDataGroupDesc clothGroup = cloth.Group(m.pCloth);
    clothGroup.pBoneIndices = boneIndices.data();
    clothGroup.pBoneWeights = boneWeights.data();

    const Canvas::MeshDataGroupDesc poleGroup = iron.Group(m.pIron);
    auto CreateMesh = [pDevice](const Canvas::MeshDataGroupDesc *pGroup, const char *name)
    {
        Canvas::MeshDataDesc desc = Canvas::MeshDataDesc::OneGroup(*pGroup);
        Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
        Gem::ThrowGemError(pDevice->CreateMeshData(desc, name, &pMesh));
        return pMesh;
    };
    const Gem::TGemPtr<Canvas::XGfxMeshData> meshData[] = {
        CreateMesh(&poleGroup, "BannerPole"),
        CreateMesh(&clothGroup, "BannerCloth"),
    };

    Canvas::ModelNodeDesc nodes[6];
    nodes[0].Name = "Banner";
    nodes[1].Name = "Pole";
    nodes[1].ParentIndex = 0;
    nodes[2].Name = "Bone0";
    nodes[2].ParentIndex = 0;
    nodes[2].LocalTransform.Translation = P(0.0f, 1.0f, kTop);
    nodes[3].Name = "Bone1";
    nodes[3].ParentIndex = 2;
    nodes[3].LocalTransform.Translation = P(0.0f, 0.0f, -kBoneSpacing);
    nodes[4].Name = "Bone2";
    nodes[4].ParentIndex = 3;
    nodes[4].LocalTransform.Translation = P(0.0f, 0.0f, -kBoneSpacing);
    nodes[5].Name = "Cloth";
    nodes[5].ParentIndex = 0;

    // Each bone's inverse bind pose maps the cloth's space, the model's, to the bone's space
    const uint32_t boneNodes[kBones] = { 2, 3, 4 };
    FloatMatrix4x4 invBindPoses[kBones];
    for (uint32_t b = 0; b < kBones; ++b)
    {
        invBindPoses[b] = Canvas::Math::IdentityMatrix<float, 4, 4>();
        invBindPoses[b][3] = FloatVector4(0.0f, -1.0f, -(kTop - kBoneSpacing * float(b)), 1.0f);
    }

    Canvas::ModelMeshDesc meshes[2];
    meshes[0].Name = "Pole";
    meshes[0].NodeIndex = 1;
    meshes[0].MeshDataIndex = 0;
    meshes[1].Name = "Cloth";
    meshes[1].NodeIndex = 5;
    meshes[1].MeshDataIndex = 1;
    meshes[1].BoneCount = kBones;
    meshes[1].pBoneNodeIndices = boneNodes;
    meshes[1].pInvBindPoses = invBindPoses;

    // Bone1 and Bone2 swing about +X, across the cloth, Bone2 a quarter period behind
    constexpr uint32_t kKeys = 13;
    constexpr float kPeriod = 3.0f;
    const float amplitudes[] = { 0.15f, 0.2f };
    float times[kKeys];
    float rotations[2][kKeys * 4];
    for (uint32_t k = 0; k < kKeys; ++k)
    {
        times[k] = kPeriod * float(k) / float(kKeys - 1);
        for (uint32_t t = 0; t < 2; ++t)
        {
            const float phase = 2.0f * float(Canvas::Math::Pi) * (float(k) / float(kKeys - 1) - 0.25f * float(t));
            const float half = 0.5f * amplitudes[t] * std::sin(phase);
            rotations[t][k * 4 + 0] = std::sin(half);
            rotations[t][k * 4 + 1] = 0.0f;
            rotations[t][k * 4 + 2] = 0.0f;
            rotations[t][k * 4 + 3] = std::cos(half);
        }
    }
    Canvas::AnimationTargetDesc targets[2];
    Canvas::AnimationTrackDesc tracks[2];
    const uint32_t trackTargets[] = { 0, 1 };
    for (uint32_t t = 0; t < 2; ++t)
    {
        targets[t].Type = Canvas::AnimationTargetType::NodeRotation;
        targets[t].Index = boneNodes[t + 1];
        tracks[t].ValueType = Canvas::AnimationValueType::Quaternion;
        tracks[t].pTimes = times;
        tracks[t].pValues = rotations[t];
        tracks[t].KeyCount = kKeys;
    }
    Canvas::AnimationClipDesc clip;
    clip.Name = "Sway";
    clip.Duration = kPeriod;
    clip.pTracks = tracks;
    clip.pTrackTargets = trackTargets;
    clip.TrackCount = 2;

    Canvas::XGfxMeshData *ppMeshData[] = { meshData[0], meshData[1] };
    Canvas::XGfxMaterial *ppMaterials[] = { m.pIron, m.pCloth };
    Canvas::ModelDesc desc;
    desc.MeshDataCount = 2;
    desc.ppMeshData = ppMeshData;
    desc.MaterialCount = 2;
    desc.ppMaterials = ppMaterials;
    desc.NodeCount = 6;
    desc.pNodes = nodes;
    desc.MeshCount = 2;
    desc.pMeshes = meshes;
    desc.AnimationTargetCount = 2;
    desc.pAnimationTargets = targets;
    desc.AnimationClipCount = 1;
    desc.pAnimationClips = &clip;

    Gem::TGemPtr<Canvas::XModel> pModel;
    Gem::ThrowGemError(pEngine->GetAssetLibrary()->CreateModel(desc, "Banner", &pModel));
    return pModel;
}

// The flower mesh, in meters, its origin at the foot of its stem: a green stem 0.5 m high, and a
// bloom on it, yellow unless a mesh instance gives its group a material of its own
constexpr uint32_t kFlowerStemGroup = 0;
constexpr uint32_t kFlowerBloomGroup = 1;

Gem::TGemPtr<Canvas::XGfxMeshData> CreateFlowerMesh(Canvas::XGfxDevice *pDevice, const VillageMaterials &m)
{
    auto P = [](float x, float y, float z) { return FloatVector4(x, y, z, 1.0f); };
    Samples::MeshBuilder stem, bloom;
    stem.AddBox(P(-0.015f, -0.015f, 0.0f), P(0.015f, 0.015f, 0.5f), 1.0f);
    bloom.AddBox(P(-0.08f, -0.08f, 0.5f), P(0.08f, 0.08f, 0.56f), 1.0f);
    Canvas::MeshDataGroupDesc groups[2];
    groups[kFlowerStemGroup] = stem.Group(m.pStem);
    groups[kFlowerBloomGroup] = bloom.Group(m.pBloom);
    Canvas::MeshDataDesc desc;
    desc.pGroups = groups;
    desc.GroupCount = 2;
    Gem::TGemPtr<Canvas::XGfxMeshData> pMesh;
    Gem::ThrowGemError(pDevice->CreateMeshData(desc, "Flower", &pMesh));
    return pMesh;
}

// A meadow of flowers around (X, Y) on the ground, a world object of its own while the app has
// it emplaced.  Failed is set when emplacing it fails, until the camera leaves it.
struct Region
{
    const char *Name;
    float X, Y;
    uint32_t Seed;
    Gem::TGemPtr<Canvas::XWorldObject> pObject;
    bool Failed = false;
};

// A weak pointer to the scene element of pObject named name, as a TElement, such as a mesh
// instance or a camera; throws Gem::Result::NotFound when it has none, and NoInterface when it
// is not a TElement
template<class TElement>
TElement *FindElement(Canvas::XWorldObject *pObject, const char *name)
{
    Canvas::XSceneElement *pElement = pObject->FindElement(name);
    if (!pElement)
        throw Gem::GemError(Gem::Result::NotFound);
    Gem::TGemPtr<TElement> pFound;
    Gem::ThrowGemError(pElement->QueryInterface(&pFound));
    return pFound.Get();
}

//------------------------------------------------------------------------------------------------
struct AppOptions
{
    int ExitFrameCount = -1;
    bool Fullscreen = false;
    bool LogFps = false;
    Canvas::GfxDebugSeverity GfxDebugSeverity = Canvas::GfxDebugSeverity::Warning;
    Canvas::GfxValidation GfxValidation = Canvas::GfxValidation::Off;
};

//------------------------------------------------------------------------------------------------
class CApp
{
    AppOptions m_Options;
    Gem::TGemPtr<Canvas::XLogger> m_pLogger;
    Gem::TGemPtr<Canvas::Platform::XWindow> m_pWindow;
    Gem::TGemPtr<Canvas::Platform::XRawInput> m_pInput;
    Gem::TGemPtr<Canvas::XGfxBackend> m_pGfxBackend;
    Gem::TGemPtr<Canvas::XEngine> m_pEngine;
    Gem::TGemPtr<Canvas::XGfxDevice> m_pDevice;
    Gem::TGemPtr<Canvas::XRenderer> m_pRenderer;
    Gem::TGemPtr<Canvas::XGfxSwapChain> m_pSwapChain;
    Gem::TGemPtr<Canvas::XGameSession> m_pSession;
    Gem::TGemPtr<Canvas::XWorld> m_pWorld;
    Gem::TGemPtr<Canvas::XGfxTexture> m_pSkyCube, m_pNightSkyCube, m_pStarsCube;
    Gem::TGemPtr<Canvas::XLight> m_pSun, m_pSkyAmbient;
    bool m_Night = false;
    VillageMaterials m_Materials;
    Gem::TGemPtr<Canvas::XModel> m_pHouseModel;
    Gem::TGemPtr<Canvas::XModel> m_pLampPostModel;
    Gem::TGemPtr<Canvas::XModel> m_pWindmillModel;
    Gem::TGemPtr<Canvas::XModel> m_pBannerModel;
    Gem::TGemPtr<Canvas::XGfxMeshData> m_pGroundMesh;
    Gem::TGemPtr<Canvas::XGfxMeshData> m_pFlowerMesh;
    std::vector<Gem::TGemPtr<Canvas::XWorldObject>> m_VillageObjects;
    std::vector<Region> m_Regions;

    // The night world, a second world of the session, with a fixed camera of its own
    Gem::TGemPtr<Canvas::XWorld> m_pNightWorld;
    Gem::TGemPtr<Canvas::XCamera> m_pNightCamera;

    // The village's views: the free camera and the cameras of the models' instances, which C
    // switches among
    struct View
    {
        const char *Label;
        Gem::TGemPtr<Canvas::XCamera> pCamera;
    };
    std::vector<View> m_VillageViews;
    size_t m_VillageView = 0;

    // The HUD, a UI graph of the session's own, so that it shows in every world
    Gem::TGemPtr<Canvas::XFont> m_pFont;
    Gem::TGemPtr<Canvas::XUIGraph> m_pHudGraph;
    Gem::TGemPtr<Canvas::XUITextElement> m_pHudText;
    std::string m_HudShown;

    // The free camera is a world object of its own, which the controls move by its root node
    Gem::TGemPtr<Canvas::XWorldObject> m_pFreeCameraObject;
    Gem::TGemPtr<Canvas::XCamera> m_pFreeCamera;
    float m_CameraYaw = 0.0f;
    float m_CameraPitch = 0.0f;

    int m_LastClientWidth = 0;
    int m_LastClientHeight = 0;

public:
    CApp(const AppOptions &options, Gem::TGemPtr<Canvas::XLogger> pLogger) :
        m_Options(options),
        m_pLogger(std::move(pLogger))
    {
    }

    bool Initialize()
    {
        const char *step = "startup";
        try
        {
            step = "create_window";
            Canvas::Platform::WindowDesc windowDesc;
            windowDesc.Title = kAppName;
            windowDesc.Width = 1280;
            windowDesc.Height = 768;
            Gem::ThrowGemError(Canvas::Platform::CreatePlatformWindow(windowDesc, &m_pWindow, &m_pInput));
            m_pWindow->Show();
            if (m_Options.Fullscreen)
                m_pWindow->SetFullscreen(true);

            step = "load_gfx_plugin";
            Gem::TGemPtr<Canvas::XPlugin> pGfxPlugin;
            Gem::ThrowGemError(Canvas::LoadPluginLibrary("CanvasGfx12.dll", &pGfxPlugin));
            Gem::ThrowGemError(pGfxPlugin->QueryInterface(&m_pGfxBackend));

            step = "create_engine";
            Canvas::EngineDesc engineDesc;
            engineDesc.pLogger = m_pLogger;
            engineDesc.pGraphicsBackend = m_pGfxBackend;
            engineDesc.GraphicsValidation = m_Options.GfxValidation;
            Gem::ThrowGemError(Canvas::CreateEngine(engineDesc, &m_pEngine));
            m_pDevice = m_pEngine->GetGfxDevice();
            m_pRenderer = m_pEngine->GetRenderer();
            m_pDevice->SetDebugMessageSeverity(m_Options.GfxDebugSeverity);

            step = "create_swap_chain";
            Gem::ThrowGemError(m_pDevice->CreateSwapChain(
                m_pWindow->GetNativeWindow(), true, &m_pSwapChain, Canvas::GfxFormat::R16G16B16A16_Float, 4));

            step = "create_world";
            Gem::ThrowGemError(m_pEngine->EmplaceGameSession("HandBuiltWorld", &m_pSession));
            Gem::ThrowGemError(m_pSession->EmplaceWorld("Village", &m_pWorld));
            Gem::ThrowGemError(m_pSession->ActivateWorld(m_pWorld));

            step = "create_sky";
            CreateSky();

            step = "create_village";
            CreateVillage();
            ApplyTimeOfDay();

            step = "create_camera";
            CreateFreeCamera();

            step = "create_night_world";
            CreateNightWorld();

            step = "create_hud";
            CreateHud();
            return true;
        }
        catch (const Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at '%s': %s", step, GemResultString(e.Result()));
            return false;
        }
        catch (const std::exception &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Initialize failed at '%s': %s", step, e.what());
            return false;
        }
    }

    int Execute()
    {
        using Clock = std::chrono::high_resolution_clock;

        struct CursorGuard
        {
            Canvas::Platform::XWindow *pWindow;
            ~CursorGuard() { pWindow->SetMouseCaptured(false); }
        } cursorGuard{ m_pWindow.Get() };

        Clock::time_point prevTime = {};
        Clock::time_point fpsTime = Clock::now();
        size_t fpsFrames = 0;
        int frameCount = 0;

        // A failure here means the sample is wrong: the loop logs it and ends the run.  Failures
        // the sample expects, such as a region that fails to emplace, are handled where they
        // happen.
        int result = 0;
        for (bool running = true; running;)
        {
            try
            {
                const Clock::time_point currTime = Clock::now();
                const float dtime = prevTime != Clock::time_point{}
                    ? std::chrono::duration<float>(currTime - prevTime).count() : 0.0f;
                prevTime = currTime;

                ++fpsFrames;
                const float fpsSeconds = std::chrono::duration<float>(currTime - fpsTime).count();
                if (m_Options.LogFps && fpsSeconds > 0.5f)
                {
                    Canvas::LogInfo(m_pLogger.Get(), "FPS: %.1f", float(fpsFrames) / fpsSeconds);
                    fpsTime = currTime;
                    fpsFrames = 0;
                }

                HandleResize();
                HandleInputAndCamera(dtime);
                UpdateRegions();
                UpdateHud();
                if (m_pInput->IsKeyDown(Key::Escape))
                    running = false;

                m_pEngine->Update(dtime);
                if (!RenderFrame())
                    running = false;

                if (m_Options.ExitFrameCount > 0 && ++frameCount >= m_Options.ExitFrameCount)
                {
                    Canvas::LogInfo(m_pLogger.Get(), "Auto-exit after %d frames", frameCount);
                    running = false;
                }
                if (!m_pWindow->PumpMessages())
                    running = false;
            }
            catch (const Gem::GemError &e)
            {
                Canvas::LogError(m_pLogger.Get(), "Frame failed: %s", GemResultString(e.Result()));
                running = false;
                result = 1;
            }
            catch (const std::exception &e)
            {
                Canvas::LogError(m_pLogger.Get(), "Frame failed: %s", e.what());
                running = false;
                result = 1;
            }
        }
        return result;
    }

private:
    // Draws one view of the whole back buffer: the active world's camera's view of it, under the
    // HUD.  Returns false, having logged why, when the frame fails.
    bool RenderFrame()
    {
        try
        {
            Gem::TGemPtr<Canvas::XGfxTexture> pBackBuffer;
            Gem::ThrowGemError(m_pSwapChain->GetBackBuffer(&pBackBuffer));

            Gem::ThrowGemError(m_pRenderer->BeginFrame());
            Gem::ThrowGemError(m_pRenderer->BeginView({ pBackBuffer, {} }));
            const bool night = m_pSession->GetActiveWorld() == m_pNightWorld.Get();
            Gem::ThrowGemError(m_pRenderer->RenderSceneGraph(night ? m_pNightCamera.Get() : m_VillageViews[m_VillageView].pCamera.Get()));
            Gem::ThrowGemError(m_pRenderer->RenderUIGraph(m_pHudGraph));
            Gem::ThrowGemError(m_pRenderer->EndView());
            Gem::ThrowGemError(m_pRenderer->EndFrame());
            Gem::ThrowGemError(m_pRenderer->Present(m_pSwapChain));
        }
        catch (const Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Rendering failed: %s", GemResultString(e.Result()));
            return false;
        }
        return true;
    }

    // The village's skies: a procedural day sky, and a night sky with stars.  ApplyTimeOfDay
    // sets the village's background.
    void CreateSky()
    {
        m_pSkyCube = CreateSkyCube(m_pDevice, "DaySky", 128, kDaySky);
        m_pNightSkyCube = CreateSkyCube(m_pDevice, "NightSky", 128, kNightSky);
        m_pStarsCube = CreateStarsCube(m_pDevice, 512);
    }

    // Sets the village to day or night: its background, with the sun's disc by day and stars by
    // night; its sun, which by night is moonlight from the same direction; the sky's ambient
    // light; and the glass, which by night glows in every window and lantern, since every house
    // and lamp post shares the one glass material.
    void ApplyTimeOfDay()
    {
        Canvas::GfxBackgroundDesc background;
        background.SunDirection = SunDirection();
        if (m_Night)
        {
            background.pSkyboxCubemapA = m_pNightSkyCube;
            background.pStarsCubemap = m_pStarsCube;
            background.StarsIntensity = 1.5f;
            m_pSun->SetColor(FloatVector4(0.55f, 0.65f, 1.0f, 1.0f));
            m_pSun->SetIntensity(0.25f);
            m_pSkyAmbient->SetColor(FloatVector4(0.25f, 0.3f, 0.5f, 1.0f));
            m_pSkyAmbient->SetIntensity(0.15f);
            m_Materials.pGlass->SetEmissiveFactor(FloatVector4(2.0f, 1.5f, 0.6f, 0.0f));
        }
        else
        {
            background.pSkyboxCubemapA = m_pSkyCube;
            background.SunColor = FloatVector4(1.0f, 0.95f, 0.85f, 1.0f);
            m_pSun->SetColor(FloatVector4(1.0f, 0.95f, 0.85f, 1.0f));
            m_pSun->SetIntensity(3.0f);
            m_pSkyAmbient->SetColor(FloatVector4(0.55f, 0.65f, 0.85f, 1.0f));
            m_pSkyAmbient->SetIntensity(0.8f);
            m_Materials.pGlass->SetEmissiveFactor(FloatVector4(0.0f, 0.0f, 0.0f, 0.0f));
        }
        m_pWorld->GetSceneGraph()->SetBackground(&background);
    }

    // The village: grass ground, the sun and the sky's ambient light, and houses along a road
    // that runs along X
    void CreateVillage()
    {
        Canvas::XSceneGraph *pSceneGraph = m_pWorld->GetSceneGraph();
        m_Materials = CreateVillageMaterials(m_pDevice);
        m_pHouseModel = CreateHouseModel(m_pEngine, m_pDevice, m_Materials);
        m_pLampPostModel = CreateLampPostModel(m_pEngine, m_pDevice, m_Materials);
        m_pWindmillModel = CreateWindmillModel(m_pEngine, m_pDevice, m_Materials);
        m_pBannerModel = CreateBannerModel(m_pEngine, m_pDevice, m_Materials);

        // The ground: one 200 m square of grass, its texture repeating every 4 m
        Samples::MeshBuilder ground;
        ground.AddQuad(FloatVector4(-100.0f, -100.0f, 0.0f, 1.0f), FloatVector4(200.0f, 0.0f, 0.0f, 0.0f),
            FloatVector4(0.0f, 200.0f, 0.0f, 0.0f), Canvas::Math::FloatVector2(50.0f, 50.0f));
        const Canvas::MeshDataGroupDesc groundGroup = ground.Group(m_Materials.pGrass);
        Canvas::MeshDataDesc groundDesc = Canvas::MeshDataDesc::OneGroup(groundGroup);
        Gem::ThrowGemError(m_pDevice->CreateMeshData(groundDesc, "Ground", &m_pGroundMesh));
        Gem::TGemPtr<Canvas::XWorldObject> pGround;
        Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(nullptr, "Ground", &pGround));
        Gem::ThrowGemError(pGround->EmplaceMeshInstance(m_pGroundMesh, 0, "Ground", nullptr));
        m_VillageObjects.push_back(pGround);

        // The sun shines from the sky's sun direction, and the sky lights what the sun misses
        Gem::TGemPtr<Canvas::XWorldObject> pSky;
        Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(nullptr, "SkyLights", &pSky));
        Canvas::Transform sunTransform;
        sunTransform.Rotation = QuaternionLookingAlong(-SunDirection(), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
        uint32_t sunNode = Canvas::InvalidIndex;
        Gem::ThrowGemError(pSky->AppendNode(0, "Sun", sunTransform, &sunNode));
        Canvas::LightDesc sun;
        sun.Type = Canvas::LightType::Directional;
        sun.Color = FloatVector4(1.0f, 0.95f, 0.85f, 1.0f);
        sun.Intensity = 3.0f;
        sun.Flags = Canvas::LightFlags::Enabled | Canvas::LightFlags::CastsShadows;
        Gem::ThrowGemError(pSky->EmplaceLight(sun, sunNode, "Sun", &m_pSun));
        Canvas::LightDesc ambient;
        ambient.Type = Canvas::LightType::Ambient;
        ambient.Color = FloatVector4(0.55f, 0.65f, 0.85f, 1.0f);
        ambient.Intensity = 0.8f;
        Gem::ThrowGemError(pSky->EmplaceLight(ambient, 0, "SkyAmbient", &m_pSkyAmbient));
        m_VillageObjects.push_back(pSky);

        // Three houses, each front door facing the road and painted a color of its own, and a
        // lamp post attached to each house's lamp spot, which carries it wherever the house goes
        struct Placement { const char *Name; float X, Y; FloatVector4 Facing; Canvas::XGfxMaterial *pDoorPaint; };
        const Placement houses[] = {
            { "House1",  0.0f, -12.0f, FloatVector4(0.0f,  1.0f, 0.0f, 0.0f), m_Materials.pDoorPaints[0] },
            { "House2", 14.0f, -12.0f, FloatVector4(0.0f,  1.0f, 0.0f, 0.0f), m_Materials.pDoorPaints[1] },
            { "House3",  7.0f,  12.0f, FloatVector4(0.0f, -1.0f, 0.0f, 0.0f), m_Materials.pDoorPaints[2] },
        };
        for (const Placement &house : houses)
        {
            Gem::TGemPtr<Canvas::XWorldObject> pHouse;
            Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(m_pHouseModel, house.Name, &pHouse));
            Canvas::Transform placement = pHouse->GetNodeTransform(0);
            placement.Translation = FloatVector4(house.X, house.Y, 0.0f, 1.0f);
            placement.Rotation = QuaternionLookingAlong(house.Facing, FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
            pHouse->SetNodeTransform(0, placement);
            Gem::ThrowGemError(FindElement<Canvas::XMeshInstance>(pHouse, "Walls")->SetMaterial(kWallsDoorGroup, house.pDoorPaint));
            m_VillageObjects.push_back(pHouse);
            if (&house == &houses[0])
                m_VillageViews.push_back({ "House1's porch", FindElement<Canvas::XCamera>(pHouse, "PorchCamera") });

            const std::string lampName = std::string(house.Name) + "Lamp";
            Gem::TGemPtr<Canvas::XWorldObject> pLamp;
            Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(m_pLampPostModel, lampName.c_str(), &pLamp));
            const uint32_t lampSpot = pHouse->FindNode("LampSpot");
            if (lampSpot == Canvas::InvalidIndex)
                throw Gem::GemError(Gem::Result::NotFound);
            Gem::ThrowGemError(pLamp->Attach(pHouse, lampSpot, false));
            m_VillageObjects.push_back(pLamp);
        }

        // A windmill past the end of the road, its sails turning toward the village
        Gem::TGemPtr<Canvas::XWorldObject> pWindmill;
        Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(m_pWindmillModel, "Windmill", &pWindmill));
        Canvas::Transform windmillPlacement = pWindmill->GetNodeTransform(0);
        windmillPlacement.Translation = FloatVector4(40.0f, 6.0f, 0.0f, 1.0f);
        windmillPlacement.Rotation = QuaternionLookingAlong(FloatVector4(-1.0f, 0.0f, 0.0f, 0.0f), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
        pWindmill->SetNodeTransform(0, windmillPlacement);
        Gem::ThrowGemError(pWindmill->GetAnimationController()->PlayByName("Turn", 0.0f));
        m_VillageObjects.push_back(pWindmill);
        m_VillageViews.push_back({ "The windmill's gallery", FindElement<Canvas::XCamera>(pWindmill, "GalleryCamera") });

        // A banner beside the road, its cloth facing the village's end and swaying
        Gem::TGemPtr<Canvas::XWorldObject> pBanner;
        Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(m_pBannerModel, "Banner", &pBanner));
        Canvas::Transform bannerPlacement = pBanner->GetNodeTransform(0);
        bannerPlacement.Translation = FloatVector4(-6.0f, -5.0f, 0.0f, 1.0f);
        bannerPlacement.Rotation = QuaternionLookingAlong(FloatVector4(-1.0f, 0.0f, 0.0f, 0.0f), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
        pBanner->SetNodeTransform(0, bannerPlacement);
        Gem::ThrowGemError(pBanner->GetAnimationController()->PlayByName("Sway", 0.0f));
        m_VillageObjects.push_back(pBanner);

        // Two meadows, one behind the camera's start and one past the windmill, which
        // UpdateRegions emplaces and removes as the camera nears and leaves them
        m_pFlowerMesh = CreateFlowerMesh(m_pDevice, m_Materials);
        m_Regions = {
            { "WestMeadow", -35.0f, 22.0f, 1, nullptr },
            { "EastMeadow", 62.0f, -22.0f, 2, nullptr },
        };
    }

    // Emplaces each region of the village within kEmplaceDistance of the camera, and removes
    // each beyond kRemoveDistance, while the village is the active world.  The gap between the
    // two keeps a camera at the boundary from emplacing and removing a region every frame.  A
    // region that fails to emplace stays out until the camera leaves it and comes back.
    void UpdateRegions()
    {
        constexpr float kEmplaceDistance = 40.0f;
        constexpr float kRemoveDistance = 50.0f;
        if (m_pSession->GetActiveWorld() != m_pWorld.Get())
            return;
        const FloatVector4 camera = m_pFreeCameraObject->GetNodeTransform(0).Translation;
        for (Region &region : m_Regions)
        {
            const float dx = camera.X - region.X, dy = camera.Y - region.Y;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (!region.pObject && !region.Failed && distance < kEmplaceDistance)
            {
                region.pObject = EmplaceRegion(region);
                region.Failed = !region.pObject;
                if (region.pObject)
                    Canvas::LogInfo(m_pLogger.Get(), "Emplaced region %s", region.Name);
            }
            else if (distance > kRemoveDistance)
            {
                region.Failed = false;
                if (region.pObject)
                {
                    Gem::ThrowGemError(m_pWorld->GetSceneGraph()->RemoveWorldObject(region.pObject));
                    region.pObject = nullptr;
                    Canvas::LogInfo(m_pLogger.Get(), "Removed region %s", region.Name);
                }
            }
        }
    }

    // A region's world object: a root node at its center, and a node for each flower, scattered
    // within 14 m of it, with a mesh instance of the flower mesh in a bloom color of its own.
    // Returns nullptr, having logged why and removed what it made, when it fails.
    Gem::TGemPtr<Canvas::XWorldObject> EmplaceRegion(const Region &region)
    {
        Gem::TGemPtr<Canvas::XWorldObject> pRegion;
        try
        {
            BuildRegion(region, pRegion);
            return pRegion;
        }
        catch (const Gem::GemError &e)
        {
            Canvas::LogError(m_pLogger.Get(), "Emplacing region %s failed: %s", region.Name, GemResultString(e.Result()));
            if (pRegion)
                m_pWorld->GetSceneGraph()->RemoveWorldObject(pRegion);
            return nullptr;
        }
    }

    // Makes region's world object in pRegion and its flowers, throwing Gem::GemError on failure
    void BuildRegion(const Region &region, Gem::TGemPtr<Canvas::XWorldObject> &pRegion)
    {
        constexpr uint32_t kFlowers = 240;
        constexpr float kRadius = 14.0f;
        Canvas::XGfxMaterial *blooms[] = {
            nullptr, m_Materials.pBloomPaints[0], m_Materials.pBloomPaints[1], m_Materials.pBloomPaints[2] };

        Gem::ThrowGemError(m_pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, region.Name, &pRegion));
        Canvas::Transform center = pRegion->GetNodeTransform(0);
        center.Translation = FloatVector4(region.X, region.Y, 0.0f, 1.0f);
        pRegion->SetNodeTransform(0, center);
        for (uint32_t i = 0; i < kFlowers; ++i)
        {
            const float angle = 2.0f * float(Canvas::Math::Pi) * Hash01(i, 0, region.Seed);
            const float r = kRadius * std::sqrt(Hash01(i, 1, region.Seed));
            const float yaw = 2.0f * float(Canvas::Math::Pi) * Hash01(i, 2, region.Seed);
            const float scale = 0.7f + 0.6f * Hash01(i, 3, region.Seed);
            Canvas::Transform flower;
            flower.Translation = FloatVector4(r * std::cos(angle), r * std::sin(angle), 0.0f, 1.0f);
            flower.Rotation = FloatQuaternion(0.0f, 0.0f, std::sin(0.5f * yaw), std::cos(0.5f * yaw));
            flower.Scale = FloatVector4(scale, scale, scale, 0.0f);
            uint32_t node = Canvas::InvalidIndex;
            Gem::ThrowGemError(pRegion->AppendNode(0, "Flower", flower, &node));
            Gem::TGemPtr<Canvas::XMeshInstance> pFlower;
            Gem::ThrowGemError(pRegion->EmplaceMeshInstance(m_pFlowerMesh, node, "Flower", &pFlower));
            Gem::ThrowGemError(pFlower->SetMaterial(kFlowerBloomGroup, blooms[uint32_t(Hash01(i, 4, region.Seed) * 4.0f) % 4]));
        }
    }

    // The HUD: a panel at the top left, with a line for the active world, the village's view, and
    // the emplaced regions, and the keys that change them
    void CreateHud()
    {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::filesystem::path fontPath = std::filesystem::path(exePath).parent_path() / "fonts" / "Inter-Regular.ttf";
        std::ifstream file(fontPath, std::ios::binary);
        if (!file)
        {
            Canvas::LogError(m_pLogger.Get(), "Cannot open font: %s", fontPath.string().c_str());
            throw Gem::GemError(Gem::Result::NotFound);
        }
        const std::vector<uint8_t> fontData((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        Gem::ThrowGemError(m_pEngine->CreateFont(fontData.data(), fontData.size(), "Inter", &m_pFont));

        Gem::ThrowGemError(m_pSession->EmplaceUIGraph(&m_pHudGraph));
        Gem::TGemPtr<Canvas::XUINode> pPanel;
        Gem::ThrowGemError(m_pHudGraph->GetRootNode()->EmplaceChildNode("HudPanel", &pPanel));
        pPanel->SetLocalPosition(Canvas::Math::FloatVector2(8.0f, 8.0f));
        pPanel->SetSize(Canvas::Math::FloatVector2(420.0f, 114.0f));
        pPanel->SetBackgroundColor(Canvas::UIColor{ 0.1f, 0.1f, 0.1f, 0.7f });
        pPanel->SetCornerRadii({ 8.0f, 8.0f, 8.0f, 8.0f });

        Gem::ThrowGemError(pPanel->EmplaceUITextElement("HudText", &m_pHudText));
        m_pHudText->SetLocalOffset(Canvas::Math::FloatVector2(10.0f, 6.0f));
        m_pHudText->SetFont(m_pFont);
        Canvas::TextLayoutConfig text;
        text.FontSize = 16.0f;
        text.Color = Canvas::UIColor{ 0.92f, 0.92f, 0.92f, 1.0f };
        m_pHudText->SetLayoutConfig(text);
    }

    // Shows the world, view, and regions in the HUD, rewriting its text only when they change
    void UpdateHud()
    {
        const bool night = m_pSession->GetActiveWorld() == m_pNightWorld.Get();
        std::string regions;
        for (const Region &region : m_Regions)
        {
            if (region.pObject)
                regions += (regions.empty() ? "" : ", ") + std::string(region.Name);
        }
        std::string text = std::string("World: ") + (night ? "Night" : "Village") + "  (Tab)\n";
        text += std::string("View: ") + (night ? "Night camera" : m_VillageViews[m_VillageView].Label) + (night ? "\n" : "  (C)\n");
        if (!night)
            text += std::string("Time: ") + (m_Night ? "Night" : "Day") + "  (N)\n";
        text += "Regions: " + (regions.empty() ? std::string("none") : regions);
        if (text != m_HudShown)
        {
            m_pHudText->SetText(text.c_str());
            m_HudShown = std::move(text);
        }
    }

    // The night world: the village's ground under a dark sky, lit by the moonlight's ambient
    // light and three lamp posts, seen from a fixed camera.  It shares the village's models and
    // mesh data.
    void CreateNightWorld()
    {
        Gem::ThrowGemError(m_pSession->EmplaceWorld("Night", &m_pNightWorld));
        Canvas::XSceneGraph *pSceneGraph = m_pNightWorld->GetSceneGraph();
        Canvas::GfxBackgroundDesc background;
        background.SolidColor = FloatVector4(0.01f, 0.015f, 0.04f, 1.0f);
        pSceneGraph->SetBackground(&background);

        Gem::TGemPtr<Canvas::XWorldObject> pGround;
        Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(nullptr, "Ground", &pGround));
        Gem::ThrowGemError(pGround->EmplaceMeshInstance(m_pGroundMesh, 0, "Ground", nullptr));
        Canvas::LightDesc moonlight;
        moonlight.Type = Canvas::LightType::Ambient;
        moonlight.Color = FloatVector4(0.35f, 0.45f, 0.8f, 1.0f);
        moonlight.Intensity = 0.15f;
        Gem::ThrowGemError(pGround->EmplaceLight(moonlight, 0, "Moonlight", nullptr));

        for (int i = 0; i < 3; ++i)
        {
            Gem::TGemPtr<Canvas::XWorldObject> pLamp;
            const std::string name = "NightLamp" + std::to_string(i + 1);
            Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(m_pLampPostModel, name.c_str(), &pLamp));
            Canvas::Transform placement = pLamp->GetNodeTransform(0);
            placement.Translation = FloatVector4(6.0f * float(i), 3.0f * float(i % 2 == 0 ? 1 : -1), 0.0f, 1.0f);
            pLamp->SetNodeTransform(0, placement);
        }

        Gem::TGemPtr<Canvas::XWorldObject> pCameraObject;
        Gem::ThrowGemError(pSceneGraph->EmplaceWorldObject(nullptr, "NightCamera", &pCameraObject));
        Canvas::CameraDesc camera;
        camera.NearClip = 0.1f;
        camera.FarClip = 200.0f;
        Gem::ThrowGemError(pCameraObject->EmplaceCamera(camera, 0, "NightCamera", &m_pNightCamera));
        Canvas::Transform view;
        view.Translation = FloatVector4(-10.0f, 0.0f, 2.5f, 1.0f);
        view.Rotation = QuaternionLookingAlong(FloatVector4(1.0f, 0.0f, -0.08f, 0.0f), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
        pCameraObject->SetNodeTransform(0, view);
    }

    void CreateFreeCamera()
    {
        Canvas::CameraDesc desc;
        desc.NearClip = 0.1f;
        desc.FarClip = 500.0f;
        desc.FovAngle = float(Canvas::Math::Pi / 4.0);
        Gem::ThrowGemError(m_pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "FreeCamera", &m_pFreeCameraObject));
        Gem::ThrowGemError(m_pFreeCameraObject->EmplaceCamera(desc, 0, "FreeCamera", &m_pFreeCamera));
        m_VillageViews.insert(m_VillageViews.begin(), { "Free camera", m_pFreeCamera });

        // Stand at eye height, looking a little above the horizon
        m_CameraYaw = 0.0f;
        m_CameraPitch = 0.1f;
        Canvas::Transform view;
        view.Translation = FloatVector4(-20.0f, 0.0f, 1.7f, 1.0f);
        view.Rotation = QuaternionLookingAlong(CameraForward(), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f));
        m_pFreeCameraObject->SetNodeTransform(0, view);
    }

    FloatVector4 CameraForward() const
    {
        const float cy = std::cos(m_CameraYaw), sy = std::sin(m_CameraYaw);
        const float cp = std::cos(m_CameraPitch), sp = std::sin(m_CameraPitch);
        return FloatVector4(cy * cp, sy * cp, sp, 0.0f);
    }

    void HandleResize()
    {
        int width = 0, height = 0;
        m_pWindow->GetClientSize(width, height);
        if (width > 0 && height > 0 && (width != m_LastClientWidth || height != m_LastClientHeight))
        {
            m_pSwapChain->ResizeBuffers(uint32_t(width), uint32_t(height));
            Gem::ThrowGemError(m_pHudGraph->SetBounds({ 0, 0, width, height }));
            m_LastClientWidth = width;
            m_LastClientHeight = height;
        }
    }

    void HandleInputAndCamera(float dtime)
    {
        const bool hasFocus = m_pWindow->HasFocus();
        if (hasFocus && (m_pInput->IsKeyDown(Key::LeftAlt) || m_pInput->IsKeyDown(Key::RightAlt)) && m_pInput->IsKeyPressed(Key::Enter))
            m_pWindow->SetFullscreen(!m_pWindow->IsFullscreen());

        // Tab switches worlds, at the session's next update
        const bool village = m_pSession->GetActiveWorld() == m_pWorld.Get();
        if (hasFocus && m_pInput->IsKeyPressed(Key::Tab))
            Gem::ThrowGemError(m_pSession->ActivateWorld(village ? m_pNightWorld.Get() : m_pWorld.Get()));

        // C switches the village's view, and N switches it between day and night
        if (hasFocus && village && m_pInput->IsKeyPressed(Key::C))
            m_VillageView = (m_VillageView + 1) % m_VillageViews.size();
        if (hasFocus && village && m_pInput->IsKeyPressed(Key::N))
        {
            m_Night = !m_Night;
            ApplyTimeOfDay();
        }

        // Holding the right mouse button controls the village's free camera, while it is the
        // view: it captures the mouse, which hides the cursor, and mouse look and WASD move the
        // camera.  Otherwise the pointer is free.
        const bool cameraControl = hasFocus && village && m_VillageView == 0 && m_pInput->IsMouseButtonDown(MouseButton::Right);
        if (cameraControl != m_pWindow->IsMouseCaptured())
            m_pWindow->SetMouseCaptured(cameraControl);
        if (!cameraControl)
            return;

        float dx = 0.0f, dy = 0.0f;
        m_pInput->GetMouseDelta(dx, dy);

        constexpr float kMouseSensitivity = 0.003f;
        constexpr float kPitchLimit = float(Canvas::Math::Pi / 2.0) - 0.01f;
        constexpr float kMoveSpeed = 8.0f;

        m_CameraYaw -= dx * kMouseSensitivity;
        m_CameraPitch = std::clamp(m_CameraPitch - dy * kMouseSensitivity, -kPitchLimit, kPitchLimit);

        const FloatVector4 forward = CameraForward();
        const FloatVector4 worldUp(0.0f, 0.0f, 1.0f, 0.0f);
        FloatMatrix4x4 rotation = Canvas::Math::IdentityMatrix<float, 4, 4>();
        rotation[0] = forward;
        Canvas::Math::ComposePointToBasisVectors(worldUp, forward, rotation[1], rotation[2]);
        const FloatVector4 left = rotation[1];

        FloatVector4 move(0.0f, 0.0f, 0.0f, 0.0f);
        if (m_pInput->IsKeyDown(Key::W)) move = move + forward;
        if (m_pInput->IsKeyDown(Key::S)) move = move - forward;
        if (m_pInput->IsKeyDown(Key::A)) move = move + left;
        if (m_pInput->IsKeyDown(Key::D)) move = move - left;
        if (m_pInput->IsKeyDown(Key::Space)) move = move + worldUp;
        if (m_pInput->IsKeyDown(Key::LeftCtrl) || m_pInput->IsKeyDown(Key::RightCtrl)) move = move - worldUp;

        const float length = std::sqrt(Canvas::Math::DotProduct(move, move));
        if (length > 1e-4f)
            move = move * (kMoveSpeed * dtime / length);

        Canvas::Transform view = m_pFreeCameraObject->GetNodeTransform(0);
        view.Translation = view.Translation + move;
        view.Rotation = Canvas::Math::QuaternionFromRotationMatrix(rotation);
        m_pFreeCameraObject->SetNodeTransform(0, view);
    }
};

//------------------------------------------------------------------------------------------------
QLog::Level ParseLogLevel(const std::string &level)
{
    if (level == "trace")    return QLog::Level::Trace;
    if (level == "debug")    return QLog::Level::Debug;
    if (level == "info")     return QLog::Level::Info;
    if (level == "error")    return QLog::Level::Error;
    if (level == "critical") return QLog::Level::Critical;
    if (level == "off")      return QLog::Level::Off;
    return QLog::Level::Warn;
}

Canvas::GfxDebugSeverity ParseGfxDebugSeverity(const std::string &severity)
{
    if (severity == "off")        return Canvas::GfxDebugSeverity::Off;
    if (severity == "corruption") return Canvas::GfxDebugSeverity::Corruption;
    if (severity == "error")      return Canvas::GfxDebugSeverity::Error;
    if (severity == "info")       return Canvas::GfxDebugSeverity::Info;
    if (severity == "verbose")    return Canvas::GfxDebugSeverity::Verbose;
    return Canvas::GfxDebugSeverity::Warning;
}

Canvas::GfxValidation ParseGfxValidation(const std::string &validation)
{
    if (validation == "debug-layer") return Canvas::GfxValidation::DebugLayer;
    if (validation == "gpu-based")   return Canvas::GfxValidation::GpuBased;
    return Canvas::GfxValidation::Off;
}

// The default log file: CanvasHandBuiltWorld_<timestamp>.log next to the executable.
std::filesystem::path DefaultLogPath()
{
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local = {};
    localtime_s(&local, &now);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d%H%M%S", &local);
    return std::filesystem::path(exePath).parent_path() / (std::string(kAppName) + "_" + stamp + ".log");
}

} // namespace

int APIENTRY WinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPSTR lpCmdLine, _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hInstance);
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(nCmdShow);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED(comHr);

    Canvas::CTokenParser tokenParser(lpCmdLine);
    std::vector<const char *> argv;
    argv.push_back(kAppName);
    for (size_t i = 0; i < tokenParser.GetTokenCount(); ++i)
        argv.push_back(tokenParser[i]);

    AppOptions options;
    std::string logFile;
    bool logConsole = false;
    std::string logLevel = "warn";
    std::string gfxMaxSev = "warning";
    std::string gfxValidation = kDefaultGfxValidation;

    try
    {
        InCommand::CommandParser parser(kAppName);
        auto &root = parser.GetAppCommandDecl();
        root.SetDescription("A Canvas world built entirely from public API calls");
        root.AddOption(InCommand::OptionType::Variable, "exitframecount")
            .SetDescription("Exit after N frames (testing)").BindTo(options.ExitFrameCount);
        root.AddOption(InCommand::OptionType::Switch, "fullscreen")
            .SetDescription("Start in borderless fullscreen").BindTo(options.Fullscreen);
        root.AddOption(InCommand::OptionType::Variable, "gfx-validation")
            .SetDescription("Graphics validation (default: debug-layer in debug builds, off in release builds)")
            .SetDomain({ "off", "debug-layer", "gpu-based" })
            .BindTo(gfxValidation);

        auto &logCmd = root.AddSubCommand("log");
        logCmd.SetDescription("Configure logging output");
        logCmd.AddOption(InCommand::OptionType::Variable, "level", 'l')
            .SetDescription("Set logging level")
            .SetDomain({ "trace", "debug", "info", "warn", "error", "critical", "off" }).BindTo(logLevel);
        logCmd.AddOption(InCommand::OptionType::Variable, "file", 'f')
            .SetDescription("Log file path (default: CanvasHandBuiltWorld_<timestamp>.log next to executable)")
            .BindTo(logFile);
        logCmd.AddOption(InCommand::OptionType::Switch, "console", 'c')
            .SetDescription("Spawn a console window with live log output").BindTo(logConsole);
        logCmd.AddOption(InCommand::OptionType::Switch, "fps")
            .SetDescription("Log FPS to the log output").BindTo(options.LogFps);
        logCmd.AddOption(InCommand::OptionType::Variable, "gfx-max-sev")
            .SetDescription("Cap graphics debug-layer verbosity, independent of the Canvas log level (with --gfx-validation other than off)")
            .SetDomain({ "off", "corruption", "error", "warning", "info", "verbose" })
            .BindTo(gfxMaxSev);

        std::ostringstream helpStream;
        parser.EnableAutoHelp("help", 'h', helpStream);
        parser.ParseArgs(int(argv.size()), argv.data());

        if (parser.WasAutoHelpRequested())
        {
            AllocConsole();
            SetConsoleTitleA("CanvasHandBuiltWorld - Help");
            FILE *pOut = nullptr;
            freopen_s(&pOut, "CONOUT$", "w", stdout);
            std::cout << helpStream.str() << std::endl;
            std::cout << "Press any key to close..." << std::endl;
            (void)_getch();
            if (pOut) fclose(pOut);
            FreeConsole();
            if (comOwned) CoUninitialize();
            return 0;
        }
    }
    catch (const InCommand::SyntaxException &e)
    {
        MessageBoxA(nullptr, e.GetMessage().c_str(), kAppName, MB_OK | MB_ICONERROR);
        if (comOwned) CoUninitialize();
        return -1;
    }

    options.GfxDebugSeverity = ParseGfxDebugSeverity(gfxMaxSev);
    options.GfxValidation = ParseGfxValidation(gfxValidation);

    const std::filesystem::path logPath = logFile.empty() ? DefaultLogPath() : std::filesystem::path(logFile);
    std::unique_ptr<CConsole> pConsole;
    if (logConsole)
        pConsole = std::make_unique<CConsole>();

    CLogSink sink(logPath, logConsole);
    auto pQLogger = std::make_unique<QLog::Logger>(sink, ParseLogLevel(logLevel));
    Gem::TGemPtr<Canvas::QLogAdapter> pAdapter;
    Gem::ThrowGemError(Gem::TGenericImpl<Canvas::QLogAdapter>::Create(&pAdapter, pQLogger.release()));
    Gem::TGemPtr<Canvas::XLogger> pLogger;
    pAdapter->QueryInterface(&pLogger);
    Canvas::LogInfo(pLogger.Get(), "Log file: %s", logPath.string().c_str());

    int result = 0;
    {
        CApp app(options, pLogger);
        if (!app.Initialize())
        {
            MessageBoxA(nullptr, "Initialization failed; see log for details.", kAppName, MB_OK | MB_ICONERROR);
            result = -1;
        }
        else
        {
            result = app.Execute();
        }
    }

    pConsole.reset();
    if (comOwned) CoUninitialize();
    return result;
}
