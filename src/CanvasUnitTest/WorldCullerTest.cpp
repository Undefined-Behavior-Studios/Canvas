//================================================================================================
// WorldCullerTest -- CWorldCuller finds the mesh instances and lights a frustum reaches, as the
// scene graph changes: nodes moving, subtrees joining and leaving, elements bound and unbound,
// and bounds changing.
//
// Uses the real CanvasCore factory and debug mesh data from the CanvasGfx12 device.  No GPU
// work is dispatched.  Each culler culls a root node of its own, outside its world's scene graph.
//================================================================================================

#include "pch.h"
#include "WorldCuller.h"

#include <algorithm>

using namespace Canvas;
using namespace Canvas::Math;

namespace CanvasUnitTest
{

namespace
{

// Debug mesh data for a triangle whose vertices are offset by `origin` in local space.
Gem::TGemPtr<XGfxMeshData> MakeTriangle(XGfxDevice* device, const FloatVector4& origin)
{
    FloatVector4 positions[] = {
        FloatVector4(origin.V[0],        origin.V[1],        origin.V[2], 1.0f),
        FloatVector4(origin.V[0] + 1.0f, origin.V[1],        origin.V[2], 1.0f),
        FloatVector4(origin.V[0],        origin.V[1] + 1.0f, origin.V[2], 1.0f),
    };
    FloatVector4 normals[] = {
        FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
        FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
        FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
    };
    Gem::TGemPtr<XGfxMeshData> pMeshData;
    EXPECT_TRUE(Succeeded(device->CreateDebugMeshData(3, positions, normals, &pMeshData, "Triangle")));
    return pMeshData;
}

// A mesh instance using `meshData`, which may be null.
Gem::TGemPtr<XMeshInstance> MakeMesh(XEngine* engine, XGfxMeshData* meshData)
{
    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(engine->CreateMeshInstance(&pMesh)));
    if (meshData)
        pMesh->SetMeshData(meshData);
    return pMesh;
}

// A node at `position` with `element`, when not null, bound to it: the last child of `parent`,
// or, when `parent` is null, a node of `world` that is out of its scene graph.
Gem::TGemPtr<XSceneNode> MakeNode(XWorld* world,
                                  XSceneNode* parent,
                                  const FloatVector4& position,
                                  XSceneElement* element)
{
    Gem::TGemPtr<XSceneNode> pNode;
    if (parent)
        EXPECT_TRUE(Succeeded(parent->EmplaceChildNode(nullptr, &pNode)));
    else
        EXPECT_TRUE(Succeeded(MakeNodeOutOfGraph(world, nullptr, &pNode)));
    pNode->SetLocalTranslation(position);
    if (element)
        EXPECT_TRUE(Succeeded(pNode->BindElement(element)));
    return pNode;
}

Gem::TGemPtr<XLight> MakeLight(XEngine* engine, LightType type, float range = 0.0f)
{
    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(engine->CreateLight(type, &pLight)));
    pLight->SetRange(range);
    return pLight;
}

// A spot light aimed along its node's +X axis, with the given full outer cone angle.
Gem::TGemPtr<XLight> MakeSpot(XEngine* engine, float range, float outerDegrees)
{
    auto pLight = MakeLight(engine, LightType::Spot, range);
    const float kDegToRad = PiF / 180.0f;
    pLight->SetSpotAngles(outerDegrees * 0.5f * kDegToRad, outerDegrees * kDegToRad);
    return pLight;
}

// Frustum of a camera at the origin looking down +X (forward = +X, side = +Y, up = +Z), with a
// 60 degree field of view, near 0.5 and far 100.
Frustum FrustumLookingAlongX()
{
    FloatMatrix4x4 view = {};
    view.M[0][2] = 1.0f; // world X -> view forward (+Z)
    view.M[1][0] = 1.0f; // world Y -> view side (+X)
    view.M[2][1] = 1.0f; // world Z -> view up (+Y)
    view.M[3][3] = 1.0f;
    const FloatMatrix4x4 proj = PerspectiveReverseZ<float>(PiF / 3.0f, 1.0f, 0.5f, 100.0f);
    return Frustum::FromViewProjection(view * proj, true);
}

// The half-space y >= yMin, as a frustum whose other planes accept everything.
Frustum HalfSpaceAboveY(float yMin)
{
    Frustum f;
    for (auto& p : f.Planes)
        p = FloatVector4(0.0f, 0.0f, 0.0f, 1.0f);
    f.Planes[Frustum::Bottom] = FloatVector4(0.0f, 1.0f, 0.0f, -yMin);
    return f;
}

template <typename T>
bool Contains(const std::vector<T*>& list, T* p)
{
    return std::find(list.begin(), list.end(), p) != list.end();
}

// What a frustum reaches
struct Found
{
    std::vector<XMeshInstance*> Meshes;
    std::vector<XLight*> Lights;
};

Found Query(CWorldCuller& culler, const Frustum& frustum = FrustumLookingAlongX())
{
    Found found;
    culler.QueryFrustum(frustum, found.Meshes, found.Lights);
    return found;
}

const FloatVector4 kInView(10.0f, 0.0f, 0.0f, 1.0f);
const FloatVector4 kBehind(-10.0f, 0.0f, 0.0f, 1.0f);
const FloatVector4 kOrigin(0.0f, 0.0f, 0.0f, 1.0f);

// An engine and device, and a culler culling a root node of its own: a node of a world that is
// out of the world's scene graph
struct CullerFixture
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    Gem::TGemPtr<XWorld> pWorld;
    Gem::TGemPtr<XSceneNode> pRoot;
    std::unique_ptr<CWorldCuller> pCuller;

    CullerFixture()
    {
        CreateTestEngineAndDevice(pEngine, pDevice);
        EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
        EXPECT_TRUE(Succeeded(MakeNodeOutOfGraph(pWorld, "CulledRoot", &pRoot)));
        pCuller = std::make_unique<CWorldCuller>(pDevice);
        pCuller->Initialize(pRoot);
    }
};

} // anonymous namespace

// A directional light's casters are the mesh instances whose shadows can fall in the frustum:
// those in it, and those outside it that the light's rays carry into it.
TEST(WorldCullerTest, DirectionalCastersReachTheFrustumAlongTheLight)
{
    CullerFixture f;
    auto pReceiver = MakeMesh(f.pEngine, MakeTriangle(f.pDevice, kOrigin));
    auto pAbove = MakeMesh(f.pEngine, MakeTriangle(f.pDevice, kOrigin));
    auto pBehind = MakeMesh(f.pEngine, MakeTriangle(f.pDevice, kOrigin));
    MakeNode(f.pWorld, f.pRoot, kInView, pReceiver);
    MakeNode(f.pWorld, f.pRoot, FloatVector4(10.0f, 0.0f, 40.0f, 1.0f), pAbove);
    MakeNode(f.pWorld, f.pRoot, kBehind, pBehind);
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pAbove.Get())) << "Above the frustum";

    std::vector<XMeshInstance*> casters;
    f.pCuller->QueryDirectionalCasters(FrustumLookingAlongX(), FloatVector4(0.0f, 0.0f, -1.0f, 0.0f), casters);
    EXPECT_TRUE(Contains(casters, pReceiver.Get())) << "In the frustum";
    EXPECT_TRUE(Contains(casters, pAbove.Get())) << "Light shining down carries its shadow into the frustum";
    EXPECT_FALSE(Contains(casters, pBehind.Get())) << "Its shadow falls behind the camera";

    f.pCuller->QueryDirectionalCasters(FrustumLookingAlongX(), FloatVector4(0.0f, 0.0f, 1.0f, 0.0f), casters);
    EXPECT_TRUE(Contains(casters, pReceiver.Get()));
    EXPECT_FALSE(Contains(casters, pAbove.Get())) << "Light shining up carries its shadow away";
}

// A node that moves, by its own transform or its parent's, is culled where it is now.
TEST(WorldCullerTest, MovedNodesAreCulledWhereTheyAre)
{
    CullerFixture f;
    auto pMesh = MakeMesh(f.pEngine, MakeTriangle(f.pDevice, kOrigin));
    auto pParent = MakeNode(f.pWorld, f.pRoot, kOrigin, nullptr);
    auto pNode = MakeNode(f.pWorld, pParent, kBehind, pMesh);
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));
    EXPECT_TRUE(f.pCuller->IsRenderableNode(pNode));

    pNode->SetLocalTranslation(kInView);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get())) << "Node moved in front of the camera";

    pParent->SetLocalTranslation(FloatVector4(-30.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get())) << "Parent moved the node behind the camera";
}

// A mesh is found by its own bounds once it has data, and drops out when it loses them.
TEST(WorldCullerTest, MeshesGainingAndLosingBounds)
{
    CullerFixture f;
    auto pMesh = MakeMesh(f.pEngine, nullptr);
    auto pNode = MakeNode(f.pWorld, f.pRoot, kBehind, pMesh);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());
    EXPECT_FALSE(f.pCuller->IsRenderableNode(pNode));

    pMesh->SetMeshData(MakeTriangle(f.pDevice, kOrigin));
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty()) << "Data behind the camera";
    EXPECT_TRUE(f.pCuller->IsRenderableNode(pNode));

    // A second mesh on the same node, whose data reaches in front of the camera
    auto pLateMesh = MakeMesh(f.pEngine, nullptr);
    EXPECT_TRUE(Succeeded(pNode->BindElement(pLateMesh)));
    pLateMesh->SetMeshData(MakeTriangle(f.pDevice, FloatVector4(20.0f, 0.0f, 0.0f, 1.0f)));
    const Found found = Query(*f.pCuller);
    EXPECT_TRUE(Contains(found.Meshes, pLateMesh.Get()));
    EXPECT_FALSE(Contains(found.Meshes, pMesh.Get())) << "Each mesh is culled by its own bounds";

    pLateMesh->SetMeshData(nullptr);
    pMesh->SetMeshData(nullptr);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());
    EXPECT_FALSE(f.pCuller->IsRenderableNode(pNode));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 2u);
}

// A subtree that leaves the graph leaves the culler at once, so its nodes and elements can be
// destroyed before the next query; one that joins is found where it is.
TEST(WorldCullerTest, SubtreesJoiningAndLeaving)
{
    CullerFixture f;
    auto pTriangle = MakeTriangle(f.pDevice, kOrigin);

    // Built away from the graph, then added
    auto pParent = MakeNode(f.pWorld, nullptr, kInView, MakeMesh(f.pEngine, pTriangle));
    auto pChildMesh = MakeMesh(f.pEngine, pTriangle);
    MakeNode(f.pWorld, pParent, FloatVector4(5.0f, 0.0f, 0.0f, 1.0f), pChildMesh);
    MakeNode(f.pWorld, pParent, kOrigin, MakeLight(f.pEngine, LightType::Point, 1.0f));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 0u);

    EXPECT_TRUE(Succeeded(pParent->Move(f.pRoot)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 2u);
    EXPECT_EQ(f.pCuller->GetLightCount(), 1u);
    Found found = Query(*f.pCuller);
    EXPECT_EQ(found.Meshes.size(), 2u);
    EXPECT_EQ(found.Lights.size(), 1u);

    // Removed, and released by everything else, before any query
    EXPECT_TRUE(Succeeded(pParent->Move(nullptr)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 0u);
    EXPECT_EQ(f.pCuller->GetLightCount(), 0u);
    pParent = nullptr;
    pChildMesh = nullptr;
    found = Query(*f.pCuller);
    EXPECT_TRUE(found.Meshes.empty());
    EXPECT_TRUE(found.Lights.empty());
}

// A node moved within the graph stays in the culler and is culled under its new parent.
TEST(WorldCullerTest, ReparentingWithinTheGraph)
{
    CullerFixture f;
    auto pMesh = MakeMesh(f.pEngine, MakeTriangle(f.pDevice, kOrigin));
    auto pFront = MakeNode(f.pWorld, f.pRoot, kInView, nullptr);
    auto pBack = MakeNode(f.pWorld, f.pRoot, kBehind, nullptr);
    auto pNode = MakeNode(f.pWorld, pFront, kOrigin, pMesh);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));

    EXPECT_TRUE(Succeeded(pNode->Move(pBack)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 1u);
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));
}

// Detaching an element removes it; binding it again, anywhere in the graph, adds it where its
// new node is; binding it to a node of another graph removes it.
TEST(WorldCullerTest, ElementsBoundAndUnbound)
{
    CullerFixture f;
    auto pMesh = MakeMesh(f.pEngine, MakeTriangle(f.pDevice, kOrigin));
    auto pFront = MakeNode(f.pWorld, f.pRoot, kInView, pMesh);
    auto pBack = MakeNode(f.pWorld, f.pRoot, kBehind, nullptr);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));

    EXPECT_TRUE(Succeeded(pMesh->Detach()));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 0u);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());

    EXPECT_TRUE(Succeeded(pBack->BindElement(pMesh)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 1u);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty()) << "Bound behind the camera";

    EXPECT_TRUE(Succeeded(pFront->BindElement(pMesh)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 1u);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get())) << "Rebound in front of it";

    auto pElsewhere = MakeNode(f.pWorld, nullptr, kInView, nullptr);
    EXPECT_TRUE(Succeeded(pElsewhere->BindElement(pMesh)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 0u);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());
}

// Many nodes added, moved, and removed between queries are each found where they are.
TEST(WorldCullerTest, ChurnBetweenQueries)
{
    CullerFixture f;
    auto pTriangle = MakeTriangle(f.pDevice, kOrigin);
    std::vector<Gem::TGemPtr<XSceneNode>> nodes;
    std::vector<Gem::TGemPtr<XMeshInstance>> meshes;
    for (int i = 0; i < 200; ++i)
    {
        meshes.push_back(MakeMesh(f.pEngine, pTriangle));
        const float x = (i % 2) ? 10.0f + float(i % 50) : -10.0f - float(i % 50);
        nodes.push_back(MakeNode(f.pWorld, f.pRoot, FloatVector4(x, 0.0f, 0.0f, 1.0f), meshes.back()));
    }
    EXPECT_EQ(Query(*f.pCuller).Meshes.size(), 100u) << "The odd ones are in view";

    for (int round = 0; round < 3; ++round)
    {
        // Every node crosses to the other side, and every fourth one leaves and comes back
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            FloatVector4 position = nodes[i]->GetLocalTranslation();
            position.V[0] = -position.V[0];
            nodes[i]->SetLocalTranslation(position);
            if (i % 4 == 0)
            {
                EXPECT_TRUE(Succeeded(nodes[i]->Move(nullptr)));
                EXPECT_TRUE(Succeeded(nodes[i]->Move(f.pRoot)));
            }
        }
        const Found found = Query(*f.pCuller);
        size_t expected = 0;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const bool inView = nodes[i]->GetLocalTranslation().V[0] > 0.0f;
            expected += inView ? 1 : 0;
            EXPECT_EQ(Contains(found.Meshes, meshes[i].Get()), inView) << "Mesh " << i << " in round " << round;
        }
        EXPECT_EQ(found.Meshes.size(), expected);
    }
    EXPECT_EQ(f.pCuller->GetMeshCount(), 200u);
}

// Giving a material displacement inflates the bounds of the meshes using it without reporting
// their nodes.  It advances the device's mesh bounds generation instead, and the next query
// culls the meshes by their inflated bounds.
TEST(WorldCullerTest, DisplacementInflatesBounds)
{
    CullerFixture f;
    Gem::TGemPtr<XGfxMaterial> pMaterial;
    EXPECT_TRUE(Succeeded(f.pDevice->CreateMaterial(&pMaterial)));

    FloatVector4 positions[] = {
        FloatVector4(0.0f, 0.0f, 0.0f, 1.0f),
        FloatVector4(1.0f, 0.0f, 0.0f, 1.0f),
        FloatVector4(0.0f, 1.0f, 0.0f, 1.0f),
    };
    FloatVector4 normals[] = {
        FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
        FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
        FloatVector4(0.0f, 0.0f, 1.0f, 0.0f),
    };
    MeshDataGroupDesc group;
    group.VertexCount = 3;
    group.pPositions  = positions;
    group.pNormals    = normals;
    group.pMaterial   = pMaterial;
    MeshDataDesc desc;
    desc.pGroups    = &group;
    desc.GroupCount = 1;
    Gem::TGemPtr<XGfxMeshData> pMeshData;
    EXPECT_TRUE(Succeeded(f.pDevice->CreateMeshData(desc, &pMeshData)));

    // Just behind the camera: x spans [-2, -1] until displacement grows it past the near plane
    auto pMesh = MakeMesh(f.pEngine, pMeshData);
    MakeNode(f.pWorld, f.pRoot, FloatVector4(-2.0f, 0.0f, 0.0f, 1.0f), pMesh);
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));

    GfxDisplacementDesc displacement = {};
    displacement.MapScale = 5.0f;
    pMaterial->SetDisplacement(&displacement);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));
}

// Directional and ambient lights, and point lights with no range, reach every query.
TEST(WorldCullerTest, LightsThatReachEverywhere)
{
    CullerFixture f;
    auto pDirectional = MakeLight(f.pEngine, LightType::Directional);
    auto pAmbient = MakeLight(f.pEngine, LightType::Ambient);
    auto pNoRange = MakeLight(f.pEngine, LightType::Point, 0.0f);
    MakeNode(f.pWorld, f.pRoot, kBehind, pDirectional);
    MakeNode(f.pWorld, f.pRoot, kBehind, pAmbient);
    MakeNode(f.pWorld, f.pRoot, kBehind, pNoRange);

    const Found found = Query(*f.pCuller, HalfSpaceAboveY(1000.0f));
    EXPECT_EQ(found.Lights.size(), 3u);
    EXPECT_TRUE(Contains(found.Lights, pDirectional.Get()));
    EXPECT_TRUE(Contains(found.Lights, pAmbient.Get()));
    EXPECT_TRUE(Contains(found.Lights, pNoRange.Get()));
}

// Point lights are culled by the sphere they reach.
TEST(WorldCullerTest, PointLightsAreCulled)
{
    CullerFixture f;
    auto pInFront = MakeLight(f.pEngine, LightType::Point, 1.0f);
    auto pSide = MakeLight(f.pEngine, LightType::Point, 1.0f);
    auto pBehind = MakeLight(f.pEngine, LightType::Point, 1.0f);
    MakeNode(f.pWorld, f.pRoot, kInView, pInFront);
    MakeNode(f.pWorld, f.pRoot, FloatVector4(10.0f, 50.0f, 0.0f, 1.0f), pSide);
    MakeNode(f.pWorld, f.pRoot, kBehind, pBehind);

    const Found found = Query(*f.pCuller);
    EXPECT_TRUE(Contains(found.Lights, pInFront.Get()));
    EXPECT_FALSE(Contains(found.Lights, pSide.Get())) << "Outside the field of view";
    EXPECT_FALSE(Contains(found.Lights, pBehind.Get())) << "Behind the camera";
}

// A spot aimed along -(1,1,1)/sqrt(3) from the origin with range 10 and a 40 degree half-angle
// aims downward, yet its rim rises above the apex to y = 10 * (sin40 * sqrt(2/3) - cos40 *
// sqrt(1/3)) ~= 0.83.  Its bounds must reach that far, and not much past it.
TEST(WorldCullerTest, TiltedSpotBoundsCoverTheLitRegion)
{
    CullerFixture f;
    auto pSpot = MakeSpot(f.pEngine, 10.0f, 80.0f);
    auto pNode = MakeNode(f.pWorld, f.pRoot, kOrigin, pSpot);

    // Orthonormal basis with row 0 (the spot axis) = -(1,1,1)/sqrt(3)
    const float s3 = 1.0f / std::sqrt(3.0f);
    const float s2 = 1.0f / std::sqrt(2.0f);
    const float s6 = 1.0f / std::sqrt(6.0f);
    FloatMatrix4x4 basis = {};
    basis.M[0][0] = -s3;      basis.M[0][1] = -s3;      basis.M[0][2] = -s3;
    basis.M[1][0] = -s2;      basis.M[1][1] =  s2;      basis.M[1][2] = 0.0f;
    basis.M[2][0] =  s6;      basis.M[2][1] =  s6;      basis.M[2][2] = -2.0f * s6;
    basis.M[3][3] = 1.0f;
    pNode->SetLocalRotation(QuaternionFromRotationMatrix(basis));

    EXPECT_TRUE(Contains(Query(*f.pCuller, HalfSpaceAboveY(0.5f)).Lights, pSpot.Get()))
        << "Lit region reaches y ~= 0.83; bounds must not be culled at y >= 0.5";
    EXPECT_FALSE(Contains(Query(*f.pCuller, HalfSpaceAboveY(1.2f)).Lights, pSpot.Get()))
        << "Lit region ends at y ~= 0.83; bounds should be tight enough to cull at y >= 1.2";
}

// The renderer lights a spot's wider cone when its inner angle exceeds its outer angle, so its
// bounds cover the wider cone too.  A spot aimed along +X with range 10 and a 170 degree cone
// reaches y = 10 * sin(85) ~= 9.96; the 20 degree cone reaches only y ~= 1.74.
TEST(WorldCullerTest, SwappedSpotAnglesBoundTheWiderCone)
{
    CullerFixture f;
    auto pSpot = MakeSpot(f.pEngine, 10.0f, 20.0f);
    MakeNode(f.pWorld, f.pRoot, kOrigin, pSpot);
    const float kDegToRad = PiF / 180.0f;
    pSpot->SetSpotAngles(170.0f * kDegToRad, 20.0f * kDegToRad);

    EXPECT_TRUE(Contains(Query(*f.pCuller, HalfSpaceAboveY(5.0f)).Lights, pSpot.Get()));
}

// Lights that move, or change their range, are culled where they reach now; a point light whose
// range becomes zero reaches everywhere, and one whose range becomes non-zero is culled again.
TEST(WorldCullerTest, LightsFollowMovesAndRangeChanges)
{
    CullerFixture f;
    auto pPoint = MakeLight(f.pEngine, LightType::Point, 1.0f);
    auto pSpot = MakeSpot(f.pEngine, 5.0f, 30.0f);
    auto pPointNode = MakeNode(f.pWorld, f.pRoot, kInView, pPoint);
    auto pSpotNode = MakeNode(f.pWorld, f.pRoot, FloatVector4(-20.0f, 0.0f, 0.0f, 1.0f), pSpot);

    Found found = Query(*f.pCuller);
    EXPECT_TRUE(Contains(found.Lights, pPoint.Get()));
    EXPECT_FALSE(Contains(found.Lights, pSpot.Get()));

    pPointNode->SetLocalTranslation(kBehind);
    pSpotNode->SetLocalTranslation(FloatVector4(20.0f, 0.0f, 0.0f, 1.0f));
    found = Query(*f.pCuller);
    EXPECT_FALSE(Contains(found.Lights, pPoint.Get())) << "Point light moved behind the camera";
    EXPECT_TRUE(Contains(found.Lights, pSpot.Get())) << "Spot light moved in front of it";

    pPoint->SetRange(15.0f);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Lights, pPoint.Get())) << "Its range reaches into view";

    pPoint->SetRange(0.0f);
    EXPECT_TRUE(Contains(Query(*f.pCuller, HalfSpaceAboveY(1000.0f)).Lights, pPoint.Get()))
        << "No range: reaches everywhere";

    pPoint->SetRange(2.0f);
    EXPECT_FALSE(Contains(Query(*f.pCuller).Lights, pPoint.Get())) << "Culled again";

    pSpot->SetRange(0.0f);
    EXPECT_TRUE(Contains(Query(*f.pCuller, HalfSpaceAboveY(1000.0f)).Lights, pSpot.Get()))
        << "Spot light with no range: reaches everywhere";
}

} // namespace CanvasUnitTest
