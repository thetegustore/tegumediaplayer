// singly linked list used everywhere in the synth (dmsynth clist.h).
// list order is behavior here: voice stealing, region lookup and note
// processing all walk these lists front to back.

#ifndef MSGS_CLIST_H
#define MSGS_CLIST_H

class CListItem {
public:
    CListItem() : m_pNext(nullptr) {}
    CListItem* GetNext() const { return m_pNext; }
    void SetNext(CListItem* pNext) { m_pNext = pNext; }
    long GetCount() const
    {
        long l = 0;
        for (const CListItem* li = this; li != nullptr; li = li->m_pNext)
            ++l;
        return l;
    }

private:
    CListItem* m_pNext;
};

// CListItem::Cat/Remove were written as members that tolerate this == NULL; the
// static forms below keep that behavior without calling through a null pointer.
inline CListItem* ListCat(CListItem* pHead, CListItem* pItem)
{
    if (pHead == nullptr)
        return pItem;
    CListItem* li = pHead;
    while (li->GetNext() != nullptr)
        li = li->GetNext();
    li->SetNext(pItem);
    return pHead;
}

inline CListItem* ListRemove(CListItem* pHead, CListItem* pItem)
{
    if (pItem == pHead)
        return pHead->GetNext();
    CListItem* prev = nullptr;
    CListItem* li = pHead;
    for (; li != nullptr && li != pItem; li = li->GetNext())
        prev = li;
    if (li == nullptr)
        return pHead;
    prev->SetNext(li->GetNext());
    li->SetNext(nullptr);
    return pHead;
}

class CList {
public:
    CList() : m_pHead(nullptr) {}
    CListItem* GetHead() const { return m_pHead; }
    void RemoveAll() { m_pHead = nullptr; }
    void Cat(CListItem* pItem) { m_pHead = ListCat(m_pHead, pItem); }
    void AddHead(CListItem* pItem)
    {
        pItem->SetNext(m_pHead);
        m_pHead = pItem;
    }
    void AddTail(CListItem* pItem)
    {
        pItem->SetNext(nullptr);
        m_pHead = ListCat(m_pHead, pItem);
    }
    // the wdmaud copies of Remove (CSynth::Mix/StealVoice) return the old head's
    // next when removing the head, without clearing the removed item's link.
    void Remove(CListItem* pItem) { m_pHead = ListRemove(m_pHead, pItem); }
    bool IsEmpty() const { return m_pHead == nullptr; }
    long GetCount() const { return m_pHead ? m_pHead->GetCount() : 0; }
    CListItem* RemoveHead()
    {
        CListItem* li = m_pHead;
        if (m_pHead)
            m_pHead = m_pHead->GetNext();
        if (li)
            li->SetNext(nullptr);
        return li;
    }

protected:
    CListItem* m_pHead;
};

#endif
