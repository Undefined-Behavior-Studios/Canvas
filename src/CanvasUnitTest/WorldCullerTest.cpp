//================================================================================================
// WorldCullerTest -- CWorldCuller finds the mesh instances and lights a frustum reaches, as the
// scene graph changes: nodes moving, world objects deactivated and deleted, elements bound and
// unbound, and bounds changing.
//
// Uses the real CanvasCore factory and debug mesh data from the CanvasGfx12 device.  No GPU
// work is dispatched.  Each test queries the culler of a world of its own, which culls the
// world's whole scene graph.
//================================================================================================

#include "pch.h"
#include "SceneGraph.h"
#include "WorldObject.h"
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
    const MeshDataGroupDesc group = MeshDataGroupDesc::PositionsAndNormals(3, positions, normals);
    MeshDataDesc desc = MeshDataDesc::OneGroup(group);
    EXPECT_TRUE(Succeeded(device->CreateMeshData(desc, "Triangle", &pMeshData)));
    return pMeshData;
}

// A node at `position`, appended under `parent`, a node of the same world object.
NodeReference MakeNode(const NodeReference& parent, const FloatVector4& position)
{
    Transform transform;
    transform.Translation = position;
    return NodeReference{ parent.pObject, AppendTestNode(parent.pObject, parent.Index, nullptr, transform) };
}

// Whether the culler counts `node` as renderable.
bool IsRenderable(CWorldCuller& culler, const NodeReference& node)
{
    return culler.IsRenderableNode(static_cast<CWorldObject*>(node.pObject), node.Index);
}

// A mesh instance on `node` using `meshData`, which may be null.
Gem::TGemPtr<XMeshInstance> MakeMesh(const NodeReference& node, XGfxMeshData* meshData)
{
    Gem::TGemPtr<XMeshInstance> pMesh;
    EXPECT_TRUE(Succeeded(node.pObject->EmplaceMeshInstance(meshData, node.Index, nullptr, &pMesh)));
    return pMesh;
}

Gem::TGemPtr<XLight> MakeLight(const NodeReference& node, LightType type, float range = 0.0f)
{
    LightDesc desc;
    desc.Type  = type;
    desc.Range = range;
    Gem::TGemPtr<XLight> pLight;
    EXPECT_TRUE(Succeeded(node.pObject->EmplaceLight(desc, node.Index, nullptr, &pLight)));
    return pLight;
}

// A spot light on `node`, aimed along its +X axis, with the given full outer cone angle.
Gem::TGemPtr<XLight> MakeSpot(const NodeReference& node, float range, float outerDegrees)
{
    auto pLight = MakeLight(node, LightType::Spot, range);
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

// An engine and device, a world, and the world's culler.  The test's nodes go under Root, the
// root node of a world object at the top level.
struct CullerFixture
{
    Gem::TGemPtr<XEngine> pEngine;
    Gem::TGemPtr<XGfxDevice> pDevice;
    Gem::TGemPtr<XWorld> pWorld;
    NodeReference Root{ nullptr, 0 };
    CWorldCuller* pCuller = nullptr;

    CullerFixture()
    {
        CreateTestEngineAndDevice(pEngine, pDevice);
        EXPECT_TRUE(Succeeded(CreateTestWorld(pEngine, &pWorld)));
        Root.pObject = EmplaceScene(pWorld);
        pCuller = &static_cast<CSceneGraph*>(pWorld->GetSceneGraph())->GetCuller();
    }
};

} // anonymous namespace

// A directional light's casters are the mesh instances whose shadows can fall in the frustum:
// those in it, and those outside it that the light's rays carry into it.
TEST(WorldCullerTest, DirectionalCastersReachTheFrustumAlongTheLight)
{
    CullerFixture f;
    auto pReceiver = MakeMesh(MakeNode(f.Root, kInView), MakeTriangle(f.pDevice, kOrigin));
    auto pAbove = MakeMesh(MakeNode(f.Root, FloatVector4(10.0f, 0.0f, 40.0f, 1.0f)), MakeTriangle(f.pDevice, kOrigin));
    auto pBehind = MakeMesh(MakeNode(f.Root, kBehind), MakeTriangle(f.pDevice, kOrigin));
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
    auto parent = MakeNode(f.Root, kOrigin);
    auto node = MakeNode(parent, kBehind);
    auto pMesh = MakeMesh(node, MakeTriangle(f.pDevice, kOrigin));
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));
    EXPECT_TRUE(IsRenderable(*f.pCuller, node));

    SetNodeTranslation(node.pObject, node.Index, kInView);
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get())) << "Node moved in front of the camera";

    SetNodeTranslation(parent.pObject, parent.Index, FloatVector4(-30.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get())) << "Parent moved the node behind the camera";
}

// A mesh is found by its own bounds once it has data, and drops out when it loses them.
TEST(WorldCullerTest, MeshesGainingAndLosingBounds)
{
    CullerFixture f;
    auto node = MakeNode(f.Root, kBehind);
    auto pMesh = MakeMesh(node, nullptr);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());
    EXPECT_FALSE(IsRenderable(*f.pCuller, node));

    pMesh->SetMeshData(MakeTriangle(f.pDevice, kOrigin));
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty()) << "Data behind the camera";
    EXPECT_TRUE(IsRenderable(*f.pCuller, node));

    // A second mesh on the same node, whose data reaches in front of the camera
    auto pLateMesh = MakeMesh(node, nullptr);
    pLateMesh->SetMeshData(MakeTriangle(f.pDevice, FloatVector4(20.0f, 0.0f, 0.0f, 1.0f)));
    const Found found = Query(*f.pCuller);
    EXPECT_TRUE(Contains(found.Meshes, pLateMesh.Get()));
    EXPECT_FALSE(Contains(found.Meshes, pMesh.Get())) << "Each mesh is culled by its own bounds";

    pLateMesh->SetMeshData(nullptr);
    pMesh->SetMeshData(nullptr);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());
    EXPECT_FALSE(IsRenderable(*f.pCuller, node));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 2u);
}

// The content of an active world object is found where it is.  The content of an inactive or
// queued world object is left out of queries, and that of a world object attached to it is
// found while that world object is active itself.  Deleting world objects takes their content
// out of the culler, so their nodes and elements can be destroyed before the next query.
TEST(WorldCullerTest, WorldObjectsInactiveQueuedAndDeleted)
{
    CullerFixture f;
    auto pTriangle = MakeTriangle(f.pDevice, kOrigin);

    Gem::TGemPtr<XWorldObject> pObject, pRider;
    EXPECT_TRUE(Succeeded(f.pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Platform", &pObject)));
    const NodeReference platform{ pObject, 0 };
    SetNodeTranslation(platform.pObject, platform.Index, kInView);
    MakeMesh(platform, pTriangle);
    auto pChildMesh = MakeMesh(MakeNode(platform, FloatVector4(5.0f, 0.0f, 0.0f, 1.0f)), pTriangle);
    MakeLight(MakeNode(platform, kOrigin), LightType::Point, 1.0f);
    EXPECT_TRUE(Succeeded(f.pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Rider", &pRider)));
    auto pRiderMesh = MakeMesh(NodeReference{ pRider, 0 }, pTriangle);
    EXPECT_TRUE(Succeeded(pRider->Attach(pObject, 0, false)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 3u);
    EXPECT_EQ(f.pCuller->GetLightCount(), 1u);
    Found found = Query(*f.pCuller);
    EXPECT_EQ(found.Meshes.size(), 3u);
    EXPECT_EQ(found.Lights.size(), 1u);

    // Inactive: left out, with the active rider found
    EXPECT_TRUE(Succeeded(f.pWorld->GetSceneGraph()->DeactivateObject(pObject)));
    found = Query(*f.pCuller);
    EXPECT_EQ(found.Meshes, std::vector<XMeshInstance*>{ pRiderMesh.Get() });
    EXPECT_TRUE(found.Lights.empty());
    EXPECT_EQ(f.pCuller->GetMeshCount(), 3u);
    EXPECT_TRUE(Succeeded(f.pWorld->GetSceneGraph()->ActivateObject(pObject)));
    EXPECT_EQ(Query(*f.pCuller).Meshes.size(), 3u);

    // Queued: left out until the next update deletes it, with the rider that no handler moves
    EXPECT_TRUE(Succeeded(f.pWorld->GetSceneGraph()->RemoveWorldObject(pObject)));
    found = Query(*f.pCuller);
    EXPECT_EQ(found.Meshes, std::vector<XMeshInstance*>{ pRiderMesh.Get() });
    EXPECT_TRUE(found.Lights.empty());
    pObject = nullptr;
    pRider = nullptr;
    pChildMesh = nullptr;
    pRiderMesh = nullptr;
    EXPECT_TRUE(Succeeded(f.pWorld->Update(0.0f)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 0u);
    EXPECT_EQ(f.pCuller->GetLightCount(), 0u);
    found = Query(*f.pCuller);
    EXPECT_TRUE(found.Meshes.empty());
    EXPECT_TRUE(found.Lights.empty());
}

// A node moved within the graph stays in the culler and is culled under its new parent.
TEST(WorldCullerTest, ReparentingWithinTheGraph)
{
    CullerFixture f;
    auto front = MakeNode(f.Root, kInView);
    auto back = MakeNode(f.Root, kBehind);
    Gem::TGemPtr<XWorldObject> pRider;
    EXPECT_TRUE(Succeeded(f.pWorld->GetSceneGraph()->EmplaceWorldObject(nullptr, "Rider", &pRider)));
    EXPECT_TRUE(Succeeded(pRider->Attach(front.pObject, front.Index, false)));
    auto pMesh = MakeMesh(NodeReference{ pRider, 0 }, MakeTriangle(f.pDevice, kOrigin));
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));

    EXPECT_TRUE(Succeeded(pRider->Attach(back.pObject, back.Index, false)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 1u);
    EXPECT_FALSE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));
}

// Emplacing an element on a node in the graph adds it where its node is; removing it removes
// it.
TEST(WorldCullerTest, ElementsEmplacedAndRemoved)
{
    CullerFixture f;
    auto front = MakeNode(f.Root, kInView);
    auto back = MakeNode(f.Root, kBehind);
    auto pMesh = MakeMesh(front, MakeTriangle(f.pDevice, kOrigin));
    EXPECT_TRUE(Contains(Query(*f.pCuller).Meshes, pMesh.Get()));

    EXPECT_TRUE(Succeeded(front.pObject->RemoveSceneElement(pMesh)));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 0u);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty());

    MakeMesh(back, MakeTriangle(f.pDevice, kOrigin));
    EXPECT_EQ(f.pCuller->GetMeshCount(), 1u);
    EXPECT_TRUE(Query(*f.pCuller).Meshes.empty()) << "Emplaced behind the camera";
}

// Many nodes added and moved between queries are each found where they are.
TEST(WorldCullerTest, ChurnBetweenQueries)
{
    CullerFixture f;
    auto pTriangle = MakeTriangle(f.pDevice, kOrigin);
    std::vector<NodeReference> nodes;
    std::vector<Gem::TGemPtr<XMeshInstance>> meshes;
    for (int i = 0; i < 200; ++i)
    {
        const float x = (i % 2) ? 10.0f + float(i % 50) : -10.0f - float(i % 50);
        nodes.push_back(MakeNode(f.Root, FloatVector4(x, 0.0f, 0.0f, 1.0f)));
        meshes.push_back(MakeMesh(nodes.back(), pTriangle));
    }
    EXPECT_EQ(Query(*f.pCuller).Meshes.size(), 100u) << "The odd ones are in view";

    for (int round = 0; round < 3; ++round)
    {
        // Every node crosses to the other side
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            FloatVector4 position = nodes[i].pObject->GetNodeTransform(nodes[i].Index).Translation;
            position.V[0] = -position.V[0];
            SetNodeTranslation(nodes[i].pObject, nodes[i].Index, position);
        }
        const Found found = Query(*f.pCuller);
        size_t expected = 0;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const bool inView = nodes[i].pObject->GetNodeTransform(nodes[i].Index).Translation.V[0] > 0.0f;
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
    EXPECT_TRUE(Succeeded(f.pDevice->CreateMaterial(nullptr, &pMaterial)));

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
    MeshDataGroupDesc group = MeshDataGroupDesc::PositionsAndNormals(3, positions, normals);
    group.pMaterial = pMaterial;
    Gem::TGemPtr<XGfxMeshData> pMeshData;
    EXPECT_TRUE(Succeeded(f.pDevice->CreateMeshData(MeshDataDesc::OneGroup(group), nullptr, &pMeshData)));

    // Just behind the camera: x spans [-2, -1] until displacement grows it past the near plane
    auto pMesh = MakeMesh(MakeNode(f.Root, FloatVector4(-2.0f, 0.0f, 0.0f, 1.0f)), pMeshData);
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
    auto pDirectional = MakeLight(MakeNode(f.Root, kBehind), LightType::Directional);
    auto pAmbient = MakeLight(MakeNode(f.Root, kBehind), LightType::Ambient);
    auto pNoRange = MakeLight(MakeNode(f.Root, kBehind), LightType::Point, 0.0f);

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
    auto pInFront = MakeLight(MakeNode(f.Root, kInView), LightType::Point, 1.0f);
    auto pSide = MakeLight(MakeNode(f.Root, FloatVector4(10.0f, 50.0f, 0.0f, 1.0f)), LightType::Point, 1.0f);
    auto pBehind = MakeLight(MakeNode(f.Root, kBehind), LightType::Point, 1.0f);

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
    auto node = MakeNode(f.Root, kOrigin);
    auto pSpot = MakeSpot(node, 10.0f, 80.0f);

    // Orthonormal basis with row 0 (the spot axis) = -(1,1,1)/sqrt(3)
    const float s3 = 1.0f / std::sqrt(3.0f);
    const float s2 = 1.0f / std::sqrt(2.0f);
    const float s6 = 1.0f / std::sqrt(6.0f);
    FloatMatrix4x4 basis = {};
    basis.M[0][0] = -s3;      basis.M[0][1] = -s3;      basis.M[0][2] = -s3;
    basis.M[1][0] = -s2;      basis.M[1][1] =  s2;      basis.M[1][2] = 0.0f;
    basis.M[2][0] =  s6;      basis.M[2][1] =  s6;      basis.M[2][2] = -2.0f * s6;
    basis.M[3][3] = 1.0f;
    SetNodeRotation(node.pObject, node.Index, QuaternionFromRotationMatrix(basis));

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
    auto pSpot = MakeSpot(MakeNode(f.Root, kOrigin), 10.0f, 20.0f);
    const float kDegToRad = PiF / 180.0f;
    pSpot->SetSpotAngles(170.0f * kDegToRad, 20.0f * kDegToRad);

    EXPECT_TRUE(Contains(Query(*f.pCuller, HalfSpaceAboveY(5.0f)).Lights, pSpot.Get()));
}

// Lights that move, or change their range, are culled where they reach now; a point light whose
// range becomes zero reaches everywhere, and one whose range becomes non-zero is culled again.
TEST(WorldCullerTest, LightsFollowMovesAndRangeChanges)
{
    CullerFixture f;
    auto pointNode = MakeNode(f.Root, kInView);
    auto spotNode = MakeNode(f.Root, FloatVector4(-20.0f, 0.0f, 0.0f, 1.0f));
    auto pPoint = MakeLight(pointNode, LightType::Point, 1.0f);
    auto pSpot = MakeSpot(spotNode, 5.0f, 30.0f);

    Found found = Query(*f.pCuller);
    EXPECT_TRUE(Contains(found.Lights, pPoint.Get()));
    EXPECT_FALSE(Contains(found.Lights, pSpot.Get()));

    SetNodeTranslation(pointNode.pObject, pointNode.Index, kBehind);
    SetNodeTranslation(spotNode.pObject, spotNode.Index, FloatVector4(20.0f, 0.0f, 0.0f, 1.0f));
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
