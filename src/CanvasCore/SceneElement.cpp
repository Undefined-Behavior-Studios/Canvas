//================================================================================================
// SceneElement
//================================================================================================

#include "pch.h"

#include "SceneElement.h"
#include "WorldObject.h"

namespace Canvas
{

//------------------------------------------------------------------------------------------------
XWorldObject *CSceneElementLink::GetWorldObjectInterface() const
{
    return m_pWorldObject;
}

//------------------------------------------------------------------------------------------------
Math::FloatMatrix4x4 CSceneElementLink::GetNodeGlobalMatrix() const
{
    return m_pWorldObject ? m_pWorldObject->GetComposedGlobalMatrix(m_Node) : Math::IdentityMatrix<float, 4, 4>();
}

//------------------------------------------------------------------------------------------------
void CSceneElementLink::NotifyBoundsChanged()
{
    if (m_pWorldObject)
        m_pWorldObject->NotifyNodeChanged(m_Node);
}

}
