#include "pch.h"
#include "SkyCubeLoader.h"

namespace Canvas
{
namespace TerrainViewer
{

namespace
{

// D3D cube face order: +X, -X, +Y, -Y, +Z, -Z (matches the array slice index
// expected by D3D12 cube SRV sampling).
constexpr const char* kFaceSuffix[6] =
{
    "posx", "negx", "posy", "negy", "posz", "negz",
};

} // anonymous namespace

bool LoadSkyCube(
    XGfxDevice*                  pDevice,
    const std::filesystem::path& assetsDir,
    const char*                  presetName,
    XGfxTexture**                ppOutCube,
    XLogger*                     pLogger)
{
    if (!pDevice || !presetName || !ppOutCube)
    {
        LogError(pLogger, "LoadSkyCube: null argument");
        return false;
    }
    *ppOutCube = nullptr;

    // Load all six faces into RAM first so we can validate dimensions before
    // committing a GPU texture allocation.
    Gem::TGemPtr<Canvas::Platform::XImage> faces[6];
    for (uint32_t i = 0; i < 6; ++i)
    {
        char filename[64];
        snprintf(filename, sizeof(filename), "sky_%s_%s.png", presetName, kFaceSuffix[i]);
        const std::filesystem::path facePath = assetsDir / filename;

        if (Gem::Failed(Canvas::Platform::LoadImageData(reinterpret_cast<const char*>(facePath.u8string().c_str()),
                Canvas::GfxFormat::R8G8B8A8_UNorm, &faces[i], pLogger)))
        {
            LogError(pLogger, "LoadSkyCube: failed to load face '%s'",
                facePath.string().c_str());
            return false;
        }
        if (faces[i]->GetWidth() != faces[0]->GetWidth() ||
            faces[i]->GetHeight() != faces[0]->GetHeight())
        {
            LogError(pLogger,
                "LoadSkyCube: face '%s' dimensions %ux%u do not match face 0 (%ux%u)",
                facePath.string().c_str(),
                faces[i]->GetWidth(), faces[i]->GetHeight(),
                faces[0]->GetWidth(), faces[0]->GetHeight());
            return false;
        }
    }

    if (faces[0]->GetWidth() != faces[0]->GetHeight())
    {
        LogError(pLogger,
            "LoadSkyCube: preset '%s' faces are not square (%ux%u)",
            presetName, faces[0]->GetWidth(), faces[0]->GetHeight());
        return false;
    }

    const uint32_t faceSize = faces[0]->GetWidth();

    GfxTextureDesc desc = GfxTextureDesc::TextureDescCube(
        GfxFormat::R8G8B8A8_UNorm_SRGB,
        faceSize,
        /*arraySize*/ 1,
        GfxTextureFlags::ShaderResource);

    Gem::TGemPtr<XGfxTexture> pCube;
    Gem::Result hr = pDevice->CreateTexture(desc, "SkyCube", &pCube);
    if (Gem::Failed(hr))
    {
        LogError(pLogger,
            "LoadSkyCube: CreateTexture failed for preset '%s' (%s)",
            presetName, GemResultString(hr));
        return false;
    }

    const uint32_t rowPitchBytes = faceSize * 4;
    for (uint32_t i = 0; i < 6; ++i)
    {
        // Subresource index for a 1-mip cube is the face index (arraySlice).
        hr = pDevice->UploadTextureRegion(
            pCube,
            /*subresourceIndex*/ i,
            /*dstX*/ 0, /*dstY*/ 0,
            faceSize, faceSize,
            faces[i]->GetPixels(), rowPitchBytes);
        if (Gem::Failed(hr))
        {
            LogError(pLogger,
                "LoadSkyCube: UploadTextureRegion failed for preset '%s' face %u (%s)",
                presetName, i, GemResultString(hr));
            return false;
        }
    }

    LogInfo(pLogger,
        "LoadSkyCube: preset '%s' loaded (6 x %ux%u faces)",
        presetName, faceSize, faceSize);

    *ppOutCube = pCube.Detach();
    return true;
}

} // namespace TerrainViewer
} // namespace Canvas
