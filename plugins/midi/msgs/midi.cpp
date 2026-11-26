// MIDI event recorders (dmsynth midi.cpp), checked against wdmaud.drv:
// CMIDIRecorder::RecordMIDI 18002dbe0, RecordMIDINote 18002dcb8, ClearMIDI 18002daf0,
// FlushMIDI 18002db60, GetData 18002dbbc.

#include "synth.h"

CMIDIDataList CMIDIRecorder::m_sFreeList;
uint32_t CMIDIRecorder::m_sUsageCount = 0;

const VREL CMIDIRecorder::m_vrMIDIToVREL[128] = {
    -9600, -8415, -7211, -6506, -6006, -5619, -5302, -5034, -4802, -4598, -4415, -4249, -4098, -3959, -3830, -3710,
    -3598, -3493, -3394, -3300, -3211, -3126, -3045, -2968, -2894, -2823, -2755, -2689, -2626, -2565, -2506, -2449,
    -2394, -2341, -2289, -2238, -2190, -2142, -2096, -2050, -2006, -1964, -1922, -1881, -1841, -1802, -1764, -1726,
    -1690, -1654, -1619, -1584, -1551, -1518, -1485, -1453, -1422, -1391, -1361, -1331, -1302, -1273, -1245, -1217,
    -1190, -1163, -1137, -1110, -1085, -1059, -1034, -1010, -985,  -961,  -938,  -914,  -891,  -869,  -846,  -824,
    -802,  -781,  -759,  -738,  -718,  -697,  -677,  -657,  -637,  -617,  -598,  -579,  -560,  -541,  -522,  -504,
    -486,  -468,  -450,  -432,  -415,  -397,  -380,  -363,  -347,  -330,  -313,  -297,  -281,  -265,  -249,  -233,
    -218,  -202,  -187,  -172,  -157,  -142,  -127,  -113,  -98,   -84,   -69,   -55,   -41,   -27,   -13,   0};

const VREL CMIDIRecorder::m_vrMIDIPercentToVREL[128] = {
    -9600, -4207, -3605, -3253, -3003, -2809, -2651, -2517, -2401, -2299, -2207, -2124, -2049, -1979, -1915, -1855,
    -1799, -1746, -1697, -1650, -1605, -1563, -1522, -1484, -1447, -1411, -1377, -1344, -1313, -1282, -1253, -1224,
    -1197, -1170, -1144, -1119, -1095, -1071, -1048, -1025, -1003, -982,  -961,  -940,  -920,  -901,  -882,  -863,
    -845,  -827,  -809,  -792,  -775,  -759,  -742,  -726,  -711,  -695,  -680,  -665,  -651,  -636,  -622,  -608,
    -595,  -581,  -568,  -555,  -542,  -529,  -517,  -505,  -492,  -480,  -469,  -457,  -445,  -434,  -423,  -412,
    -401,  -390,  -379,  -369,  -359,  -348,  -338,  -328,  -318,  -308,  -299,  -289,  -280,  -270,  -261,  -252,
    -243,  -234,  -225,  -216,  -207,  -198,  -190,  -181,  -173,  -165,  -156,  -148,  -140,  -132,  -124,  -116,
    -109,  -101,  -93,   -86,   -78,   -71,   -63,   -56,   -49,   -42,   -34,   -27,   -20,   -13,   -6,    0};

CMIDIRecorder::CMIDIRecorder()
{
    m_sUsageCount++;
    m_lCurrentData = 0;
    m_stCurrentTime = 0;
}

CMIDIRecorder::~CMIDIRecorder()
{
    ClearMIDI(0x7FFFFFFF);
    m_sUsageCount--;
    if (!m_sUsageCount) {
        CMIDIData* pMD;
        while ((pMD = m_sFreeList.RemoveHead()) != nullptr)
            delete pMD;
    }
}

// wdmaud's copy ignores stTime and compares against 0 (every caller passes 0), so the
// whole list goes back to the free pool.
int CMIDIRecorder::FlushMIDI(STIME stTime)
{
    CMIDIData* pLast = nullptr;
    for (CMIDIData* pMD = m_EventList.GetHead(); pMD != nullptr; pMD = pMD->GetNext()) {
        if (pMD->m_stTime >= stTime) {
            if (pLast == nullptr)
                m_EventList.RemoveAll();
            else
                pLast->SetNext(nullptr);
            m_sFreeList.Cat(pMD);
            break;
        }
        pLast = pMD;
    }
    return m_EventList.IsEmpty();
}

int CMIDIRecorder::ClearMIDI(STIME stTime)
{
    CMIDIData* pMD;
    while ((pMD = m_EventList.GetHead()) != nullptr) {
        if (pMD->m_stTime >= stTime)
            break;
        m_EventList.RemoveHead();
        m_stCurrentTime = pMD->m_stTime;
        m_lCurrentData = pMD->m_lData;
        m_sFreeList.AddHead(pMD);
    }
    return m_EventList.IsEmpty();
}

int CMIDIRecorder::RecordMIDINote(STIME stTime, int32_t lData)
{
    CMIDIData* pMD = m_sFreeList.RemoveHead();
    if (!pMD)
        pMD = new CMIDIData;
    CMIDIData* pScan = m_EventList.GetHead();
    pMD->m_stTime = stTime;
    pMD->m_lData = lData;
    if (pScan == nullptr || pScan->m_stTime > stTime) {
        m_EventList.AddHead(pMD);
        return 1;
    }
    // equal timestamps keep arrival order: insert after the last event at <= stTime
    for (;;) {
        CMIDIData* pNext = pScan->GetNext();
        if (pNext == nullptr) {
            pScan->SetNext(pMD);
            break;
        }
        if (pNext->m_stTime > stTime) {
            pMD->SetNext(pNext);
            pScan->SetNext(pMD);
            break;
        }
        pScan = pNext;
    }
    return 1;
}

int CMIDIRecorder::RecordMIDI(STIME stTime, int32_t lData)
{
    CMIDIData* pMD = m_sFreeList.RemoveHead();
    if (!pMD)
        pMD = new CMIDIData;
    CMIDIData* pScan = m_EventList.GetHead();
    pMD->m_stTime = stTime;
    pMD->m_lData = lData;
    if (pScan == nullptr || pScan->m_stTime > stTime) {
        m_EventList.AddHead(pMD);
        return 1;
    }
    for (;;) {
        // an identical (time, value) event already queued drops the new one
        if (pScan->m_stTime == stTime && pScan->m_lData == lData) {
            m_sFreeList.AddHead(pMD);
            break;
        }
        CMIDIData* pNext = pScan->GetNext();
        if (pNext == nullptr) {
            pScan->SetNext(pMD);
            break;
        }
        if (pNext->m_stTime > stTime) {
            pMD->SetNext(pNext);
            pScan->SetNext(pMD);
            break;
        }
        pScan = pNext;
    }
    return 1;
}

int32_t CMIDIRecorder::GetData(STIME stTime)
{
    int32_t lData = m_lCurrentData;
    for (CMIDIData* pMD = m_EventList.GetHead(); pMD; pMD = pMD->GetNext()) {
        if (pMD->m_stTime > stTime)
            break;
        lData = pMD->m_lData;
    }
    return lData;
}

int CNoteIn::RecordNote(STIME stTime, CNote* pNote)
{
    int32_t lData = pNote->m_bPart << 16;
    lData |= pNote->m_bKey << 8;
    lData |= pNote->m_bVelocity;
    return RecordMIDINote(stTime, lData);
}

int CNoteIn::RecordEvent(STIME stTime, uint32_t dwPart, uint32_t dwCommand, uint8_t bData)
{
    int32_t lData = (int32_t)dwPart;
    lData <<= 8;
    lData |= dwCommand;
    lData <<= 8;
    lData |= bData;
    return RecordMIDINote(stTime, lData);
}

int CNoteIn::GetNote(STIME stTime, CNote* pNote)
{
    CMIDIData* pMD = m_EventList.GetHead();
    if (pMD != nullptr && pMD->m_stTime <= stTime) {
        pNote->m_stTime = pMD->m_stTime;
        pNote->m_bPart = (uint8_t)(pMD->m_lData >> 16);
        pNote->m_bKey = (uint8_t)(pMD->m_lData >> 8);
        pNote->m_bVelocity = (uint8_t)pMD->m_lData;
        m_EventList.RemoveHead();
        m_sFreeList.AddHead(pMD);
        return 1;
    }
    return 0;
}

// pending notes become note-offs (velocity 0) due right now
void CNoteIn::FlushMIDI(STIME stTime)
{
    for (CMIDIData* pMD = m_EventList.GetHead(); pMD != nullptr; pMD = pMD->GetNext()) {
        if (pMD->m_stTime >= stTime) {
            pMD->m_stTime = stTime;
            pMD->m_lData &= 0xFFFFFF00;
        }
    }
}

CPitchBendIn::CPitchBendIn()
{
    m_lCurrentData = 0x2000;
    m_prRange = 200;
}

PREL CPitchBendIn::GetPitch(STIME stTime)
{
    PREL prResult = (PREL)GetData(stTime);
    prResult -= 0x2000;
    prResult *= m_prRange;
    prResult >>= 13;
    return prResult;
}

CVolumeIn::CVolumeIn()
{
    m_lCurrentData = 100;
}

CExpressionIn::CExpressionIn()
{
    m_lCurrentData = 127;
}

CPanIn::CPanIn()
{
    m_lCurrentData = 64;
}

CReverbIn::CReverbIn()
{
    m_lCurrentData = 40;
}

CCutOffFreqIn::CCutOffFreqIn()
{
    m_lCurrentData = 64;
}
