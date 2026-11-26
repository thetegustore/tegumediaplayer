// CSynth (dmsynth csynth.cpp), checked against wdmaud.drv: ctor 18002472c,
// Mix 180024f88, Open 1800253f0, StealNotes 180025de0, StealVoice 180025e94,
// OldestVoice 180025368, QueueVoice 1800256a8, SetNumChannelGroups 1800258ec,
// PlayBuffer 180025574.
//
// left out: the performance statistics (only read by GetRunningStats), the critical
// sections, and reverb. MSGS opens the synth with fReverb = 0 and nothing in wdmaud
// turns it on later, so SVerb never runs.

#include "synth.h"

CSynth::CSynth()
{
    m_pdwBusIDs = nullptr;
    m_pdwFuncIDs = nullptr;
    m_plPitchBends = nullptr;
    m_dwBufferCount = 0;
    for (int nIndex = 0; nIndex < MAX_NUM_VOICES; nIndex++)
        m_VoicesFree.AddHead(new CVoice);
    for (int nIndex = 0; nIndex < NUM_EXTRA_VOICES; nIndex++)
        m_VoicesExtra.AddHead(new CVoice);
    m_ppControl = nullptr;
    m_dwControlCount = 0;
    m_nMaxVoices = MAX_NUM_VOICES;
    m_nExtraVoices = NUM_EXTRA_VOICES;
    m_fAllowPanWhilePlayingNote = 1;
    m_fAllowVolumeChangeWhilePlayingNote = 1;
    m_stLastTime = 0;
    m_dwSampleRate = 22050;
    m_dwStereo = 0;
    m_stMinSpan = 0;
    m_stMaxSpan = 0;
    SetSampleRate(22050);
    SetStereoMode(BUFFERFLAG_INTERLEAVED);
    SetGainAdjust(600);
}

CSynth::~CSynth()
{
    Close();
    CVoice* pVoice;
    while ((pVoice = m_VoicesInUse.RemoveHead()) != nullptr) {
        pVoice->ClearVoice();
        delete pVoice;
    }
    while ((pVoice = m_VoicesFree.RemoveHead()) != nullptr)
        delete pVoice;
    while ((pVoice = m_VoicesExtra.RemoveHead()) != nullptr)
        delete pVoice;
}

int16_t CSynth::ChangeVoiceCount(CVoiceList* pList, int16_t nOld, int16_t nCount)
{
    if (nCount > nOld) {
        for (int16_t nNew = nCount - nOld; nNew != 0; nNew--)
            pList->AddHead(new CVoice);
    } else {
        for (int16_t nNew = nOld - nCount; nNew > 0; nNew--) {
            CVoice* pVoice = pList->RemoveHead();
            if (pVoice == nullptr) {
                nCount += nNew;
                break;
            }
            delete pVoice;
        }
    }
    return nCount;
}

int32_t CSynth::SetMaxVoices(int16_t nVoices, int16_t nTempVoices)
{
    if (nVoices < 1)
        nVoices = 1;
    if (nTempVoices < 1)
        nTempVoices = 1;
    m_nMaxVoices = ChangeVoiceCount(&m_VoicesFree, m_nMaxVoices, nVoices);
    m_nExtraVoices = ChangeVoiceCount(&m_VoicesExtra, m_nExtraVoices, nTempVoices);
    return 0;
}

int32_t CSynth::SetNumChannelGroups(uint32_t dwCableCount)
{
    if (dwCableCount < 1 || dwCableCount > MAX_CHANNEL_GROUPS)
        return (int32_t)0x80070057; // E_INVALIDARG
    if (m_dwControlCount == dwCableCount)
        return 0;
    CControlLogic** ppControl = new CControlLogic*[dwCableCount];
    uint32_t dwX;
    for (dwX = 0; dwX < dwCableCount; dwX++)
        ppControl[dwX] = nullptr;
    if (m_dwControlCount < dwCableCount) {
        for (dwX = 0; dwX < m_dwControlCount; dwX++)
            ppControl[dwX] = m_ppControl[dwX];
        for (; dwX < dwCableCount; dwX++) {
            ppControl[dwX] = new CControlLogic;
            ppControl[dwX]->Init(&m_Instruments, this);
            ppControl[dwX]->SetGainAdjust(m_vrGainAdjust);
        }
    } else {
        AllNotesOff();
        for (dwX = 0; dwX < dwCableCount; dwX++)
            ppControl[dwX] = m_ppControl[dwX];
        for (; dwX < m_dwControlCount; dwX++)
            delete m_ppControl[dwX];
    }
    delete[] m_ppControl;
    m_ppControl = ppControl;
    m_dwControlCount = dwCableCount;
    return 0;
}

void CSynth::SetGainAdjust(VREL vrGainAdjust)
{
    m_vrGainAdjust = vrGainAdjust;
    for (uint32_t idx = 0; idx < m_dwControlCount; idx++)
        m_ppControl[idx]->SetGainAdjust(m_vrGainAdjust);
}

int32_t CSynth::Open(uint32_t dwCableCount, uint32_t dwVoices, int fReverb)
{
    (void)fReverb;
    if (dwCableCount < 1 || dwCableCount > MAX_CHANNEL_GROUPS)
        return (int32_t)0x80070057;
    if (m_ppControl)
        return (int32_t)0x80004005; // already open
    int32_t hr = SetNumChannelGroups(dwCableCount);
    if (hr >= 0) {
        int16_t nTemp = (int16_t)dwVoices / 4;
        if (nTemp < 4)
            nTemp = 4;
        SetMaxVoices((int16_t)dwVoices, nTemp);
    }
    // the control logics were created with the constructor's 600 and keep it; the
    // mixer reads this field, which is 0 from here on
    m_vrGainAdjust = 0;
    return hr;
}

int32_t CSynth::Close()
{
    AllNotesOff();
    for (uint32_t dwX = 0; dwX < m_dwControlCount; dwX++)
        delete m_ppControl[dwX];
    m_dwControlCount = 0;
    delete[] m_ppControl;
    m_ppControl = nullptr;
    m_stLastTime = 0;
    return 0;
}

int32_t CSynth::SetSampleRate(uint32_t dwSampleRate)
{
    if (dwSampleRate == 0)
        return (int32_t)0x80070057;
    AllNotesOff();
    m_stLastTime = m_stLastTime * dwSampleRate / m_dwSampleRate;
    m_dwSampleRate = dwSampleRate;
    m_stMinSpan = dwSampleRate / 100;      // 10 ms
    m_stMaxSpan = (dwSampleRate + 19) / 20; // 50 ms
    m_Instruments.SetSampleRate(dwSampleRate);
    return 0;
}

int32_t CSynth::Activate(uint32_t dwSampleRate, uint32_t dwBufferFlags)
{
    m_stLastTime = 0;
    SetSampleRate(dwSampleRate);
    SetStereoMode(dwBufferFlags);
    return 0;
}

int32_t CSynth::SetStereoMode(uint32_t dwBufferFlags)
{
    m_dwStereo = (dwBufferFlags & (BUFFERFLAG_INTERLEAVED | BUFFERFLAG_MULTIBUFFER)) ? 1 : 0;
    return 0;
}

bool CSynth::BusIDToFunctionID(uint32_t dwBusID, uint32_t* pdwFunctionID, int32_t* plPitchBends, uint32_t* pdwIndex)
{
    for (uint32_t nIndexSinkIds = 0; nIndexSinkIds < m_dwBufferCount; nIndexSinkIds++) {
        if (m_pdwBusIDs[nIndexSinkIds] == dwBusID) {
            *pdwFunctionID = m_pdwFuncIDs[nIndexSinkIds];
            if (plPitchBends)
                *plPitchBends = m_plPitchBends[nIndexSinkIds];
            if (pdwIndex)
                *pdwIndex = nIndexSinkIds;
            return true;
        }
    }
    return false;
}

void CSynth::Mix(int16_t** ppvBuffer, uint32_t* pdwIDs, uint32_t* pdwFuncIDs, int32_t* plPitchBends,
                 uint32_t dwBufferCount, uint32_t dwBufferFlags, uint32_t dwLength, int64_t llPosition)
{
    m_pdwBusIDs = pdwIDs;
    m_pdwFuncIDs = pdwFuncIDs;
    m_plPitchBends = plPitchBends;
    m_dwBufferCount = dwBufferCount;

    STIME stEndTime = llPosition + dwLength;
    StealNotes(stEndTime);

    // StartMix: the mix runs at half scale and FinishMix doubles it back
    for (uint32_t i = 0; i < dwBufferCount; i++) {
        if ((dwBufferFlags & BUFFERFLAG_INTERLEAVED) && i > 0)
            break;
        uint32_t dwLen = dwLength << (dwBufferFlags & BUFFERFLAG_INTERLEAVED);
        for (uint32_t dwIndex = 0; dwIndex < dwLen; dwIndex++)
            ppvBuffer[i][dwIndex] = (int16_t)(ppvBuffer[i][dwIndex] * 2);
    }

    for (uint32_t dwX = 0; dwX < m_dwControlCount; dwX++) {
        m_ppControl[dwX]->QueueNotes(llPosition, stEndTime);
        // QueueWaves is a no-op without DX8 wave downloads
    }

    CVoice* pNextVoice;
    for (CVoice* pVoice = m_VoicesInUse.GetHead(); pVoice != nullptr; pVoice = pNextVoice) {
        if (pVoice->m_stWaveStopTime && pVoice->m_stWaveStopTime < stEndTime)
            pVoice->StopVoice(pVoice->m_stWaveStopTime);
        pNextVoice = pVoice->GetNext();
        pVoice->Mix(ppvBuffer, dwBufferFlags, dwLength, llPosition, stEndTime);
        if (pVoice->m_fInUse == 0) {
            m_VoicesInUse.Remove(pVoice);
            m_VoicesFree.AddHead(pVoice);
        }
    }

    for (uint32_t dwX = 0; dwX < m_dwControlCount; dwX++)
        m_ppControl[dwX]->ClearMIDI(stEndTime);

    // FinishMix
    for (uint32_t i = 0; i < dwBufferCount; i++) {
        if ((dwBufferFlags & BUFFERFLAG_INTERLEAVED) && i > 0)
            break;
        uint32_t dwLen = dwLength << (dwBufferFlags & BUFFERFLAG_INTERLEAVED);
        int16_t* pBuffer = ppvBuffer[i];
        for (uint32_t dwIndex = 0; dwIndex < dwLen; dwIndex++) {
            int32_t lTemp = pBuffer[dwIndex];
            lTemp <<= 1;
            if (lTemp < -32767)
                lTemp = -32767;
            if (lTemp > 32767)
                lTemp = 32767;
            pBuffer[dwIndex] = (int16_t)lTemp;
        }
    }

    if (stEndTime > m_stLastTime)
        m_stLastTime = stEndTime;
    m_pdwBusIDs = nullptr;
    m_pdwFuncIDs = nullptr;
    m_plPitchBends = nullptr;
    m_dwBufferCount = 0;
}

// next voice to quick-stop when the extra pool runs low: not already tagged, lowest
// priority, released voices before held ones (quietest first), else oldest held
CVoice* CSynth::OldestVoice()
{
    CVoice* pBest = m_VoicesInUse.GetHead();
    if (pBest) {
        for (CVoice* pVoice = pBest->GetNext(); pVoice; pVoice = pVoice->GetNext()) {
            if (pVoice->m_fTag)
                continue;
            if (pBest->m_fTag) {
                pBest = pVoice;
            } else if (pVoice->m_dwPriority <= pBest->m_dwPriority) {
                if (pVoice->m_fNoteOn) {
                    if (pBest->m_fNoteOn && pBest->m_stStartTime > pVoice->m_stStartTime)
                        pBest = pVoice;
                } else if (pBest->m_fNoteOn || pBest->m_vrVolume > pVoice->m_vrVolume) {
                    pBest = pVoice;
                }
            }
        }
        if (pBest->m_fTag)
            pBest = nullptr;
    }
    return pBest;
}

// out of free and extra voices: take one outright
CVoice* CSynth::StealVoice(uint32_t dwPriority)
{
    CVoice* pBest = nullptr;
    for (CVoice* pVoice = m_VoicesInUse.GetHead(); pVoice != nullptr; pVoice = pVoice->GetNext()) {
        if (pVoice->m_dwPriority > dwPriority)
            continue;
        if (!pBest) {
            pBest = pVoice;
        } else if (pVoice->m_fNoteOn == 0) {
            if (pBest->m_fNoteOn == 1 || pBest->m_vrVolume > pVoice->m_vrVolume)
                pBest = pVoice;
        } else if (pBest->m_stStartTime > pVoice->m_stStartTime) {
            pBest = pVoice;
        }
    }
    if (pBest != nullptr) {
        pBest->ClearVoice();
        pBest->m_fInUse = 0;
        m_VoicesInUse.Remove(pBest);
        pBest->SetNext(nullptr);
    }
    return pBest;
}

// sorted by priority, older voices later within a priority level
void CSynth::QueueVoice(CVoice* pVoice)
{
    CVoice* pScan = m_VoicesInUse.GetHead();
    if (!pScan || pScan->m_dwPriority > pVoice->m_dwPriority) {
        m_VoicesInUse.AddHead(pVoice);
        return;
    }
    for (CVoice* pNext = pScan->GetNext(); pNext; pNext = pNext->GetNext()) {
        if (pNext->m_dwPriority > pVoice->m_dwPriority) {
            pScan->SetNext(pVoice);
            pVoice->SetNext(pNext);
            return;
        }
        pScan = pNext;
    }
    pScan->SetNext(pVoice);
    pVoice->SetNext(nullptr);
}

// keep m_nExtraVoices spare: refill the extra pool from the free list, and if that
// isn't enough, quick-stop the oldest voices so they come back after their release
void CSynth::StealNotes(STIME stTime)
{
    int32_t lToMove = m_nExtraVoices - m_VoicesExtra.GetCount();
    if (lToMove <= 0)
        return;
    for (; lToMove > 0; lToMove--) {
        CVoice* pVoice = m_VoicesFree.RemoveHead();
        if (pVoice == nullptr)
            break;
        m_VoicesExtra.AddHead(pVoice);
    }
    if (lToMove > 0) {
        for (CVoice* pVoice = m_VoicesInUse.GetHead(); pVoice; pVoice = pVoice->GetNext()) {
            if (pVoice->m_fTag) // already on its way out
                lToMove--;
        }
        for (; lToMove > 0; lToMove--) {
            CVoice* pVoice = OldestVoice();
            if (pVoice == nullptr)
                break;
            pVoice->QuickStopVoice(stTime);
        }
    }
}

int32_t CSynth::AllNotesOff()
{
    CVoice* pVoice;
    while ((pVoice = m_VoicesInUse.RemoveHead()) != nullptr) {
        pVoice->ClearVoice();
        pVoice->m_fInUse = 0;
        m_VoicesFree.AddHead(pVoice);
    }
    return 0;
}

// cbBuffer <= 4 is a short message, anything longer goes to the sysex parser.
// ulCable 0 means every channel group.
int32_t CSynth::PlayBuffer(STIME stTime, const uint8_t* lpBuffer, uint32_t cbBuffer, uint32_t ulCable)
{
    if (ulCable > m_dwControlCount)
        return 0;
    if (cbBuffer > 4) {
        if (ulCable != 0) {
            m_ppControl[ulCable - 1]->RecordSysEx(cbBuffer, lpBuffer, stTime);
        } else {
            for (; ulCable < m_dwControlCount; ulCable++)
                m_ppControl[ulCable]->RecordSysEx(cbBuffer, lpBuffer, stTime);
        }
    } else if (ulCable != 0) {
        m_ppControl[ulCable - 1]->RecordMIDI(stTime, lpBuffer[0], lpBuffer[1], lpBuffer[2]);
    } else {
        for (; ulCable < m_dwControlCount; ulCable++)
            m_ppControl[ulCable]->RecordMIDI(stTime, lpBuffer[0], lpBuffer[1], lpBuffer[2]);
    }
    return 0;
}
