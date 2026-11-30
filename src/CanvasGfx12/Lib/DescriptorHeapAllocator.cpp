//================================================================================================
// CDescriptorHeapAllocator - Implementation.
//================================================================================================

#include "pch.h"
#include "DescriptorHeapAllocator.h"

//------------------------------------------------------------------------------------------------
void CDescriptorHeapAllocator::Initialize(UINT baseSlot, UINT count)
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_NextFree.assign(count, kInvalidSlot); // throw(std::bad_alloc)
    m_FreeHeads.clear();
    m_Base = baseSlot;
    m_Next = baseSlot;
    m_End  = baseSlot + count;
}

//------------------------------------------------------------------------------------------------
UINT CDescriptorHeapAllocator::Allocate(UINT count)
{
    if (count == 0)
        return kInvalidSlot;

    std::lock_guard<std::mutex> lock(m_Mutex);

    // Reuse a previously-freed block of this exact size if one is available.
    auto it = m_FreeHeads.find(count);
    if (it != m_FreeHeads.end() && it->second != kInvalidSlot)
    {
        const UINT base = it->second;
        it->second = m_NextFree[base - m_Base];
        m_NextFree[base - m_Base] = kInvalidSlot;
        return base;
    }

    // Otherwise carve fresh slots off the bump pointer.  Subtraction avoids overflow since
    // m_Next never exceeds m_End.
    if (m_End - m_Next < count)
        return kInvalidSlot;  // region exhausted

    // The size's list head is made here, so that Free only relinks.
    if (it == m_FreeHeads.end())
        m_FreeHeads.emplace(count, kInvalidSlot); // throw(std::bad_alloc)

    const UINT base = m_Next;
    m_Next += count;
    return base;
}

//------------------------------------------------------------------------------------------------
void CDescriptorHeapAllocator::Free(UINT baseSlot, UINT count)
{
    if (count == 0 || baseSlot == kInvalidSlot)
        return;

    std::lock_guard<std::mutex> lock(m_Mutex);
    auto it = m_FreeHeads.find(count);
    assert(it != m_FreeHeads.end() && baseSlot >= m_Base && baseSlot < m_End);
    if (it == m_FreeHeads.end())
        return;

    m_NextFree[baseSlot - m_Base] = it->second;
    it->second = baseSlot;
}
