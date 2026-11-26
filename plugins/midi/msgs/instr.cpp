// instrument storage and the DirectMusic download parser (dmsynth instr.cpp), checked
// against wdmaud.drv: CInstManager::Download 180026464, DownloadInstrument 180026aa0,
// DownloadWave 180026df4, CSourceRegion::Download 180026910,
// CSourceArticulation::Download 180026584, TimeCents2Samples 1800273ec,
// Verify 180027698/180027758/180027844/18002795c, CopyFromWave 1800263c0.

#include <math.h>
#include <string.h>

#include <windows.h>

#include <mmsystem.h>
#include <dmdls.h>
#include <dmusicc.h>

#include "synth.h"

CSourceLFO::CSourceLFO()
{
    m_pfFrequency = 3804;
    m_stDelay = 0;
    m_prMWPitchScale = 0;
    m_vrMWVolumeScale = 0;
    m_vrVolumeScale = 0;
    m_prPitchScale = 0;
    m_prCPPitchScale = 0;
    m_vrCPVolumeScale = 0;
    m_prCutoffScale = 0;
    m_prMWCutoffScale = 0;
    m_prCPCutoffScale = 0;
}

void CSourceLFO::Init(uint32_t dwSampleRate)
{
    m_pfFrequency = (PFRACT)((256 * 4096 * 16 * 5) / dwSampleRate); // 5 Hz
    m_stDelay = 0;
    m_prMWPitchScale = 0;
    m_vrMWVolumeScale = 0;
    m_vrVolumeScale = 0;
    m_prPitchScale = 0;
    m_prCPPitchScale = 0;
    m_vrCPVolumeScale = 0;
    m_prCutoffScale = 0;
    m_prMWCutoffScale = 0;
    m_prCPCutoffScale = 0;
}

void CSourceLFO::SetSampleRate(int32_t lChange)
{
    if (lChange > 0) {
        m_stDelay <<= lChange;
        m_pfFrequency <<= lChange;
    } else {
        m_stDelay >>= -lChange;
        m_pfFrequency >>= -lChange;
    }
}

void CSourceLFO::Verify()
{
    FORCEBOUNDS(m_pfFrequency, 64, 7600);
    FORCEBOUNDS(m_stDelay, 0, 441000);
    FORCEBOUNDS(m_vrVolumeScale, -1200, 1200);
    FORCEBOUNDS(m_vrMWVolumeScale, -1200, 1200);
    FORCEBOUNDS(m_prPitchScale, -1200, 1200);
    FORCEBOUNDS(m_prMWPitchScale, -1200, 1200);
    FORCEBOUNDS(m_prCPPitchScale, -1200, 1200);
    FORCEBOUNDS(m_vrCPVolumeScale, -1200, 1200);
    FORCEBOUNDS(m_prCutoffScale, -12800, 12800);
    FORCEBOUNDS(m_prMWCutoffScale, -12800, 12800);
    FORCEBOUNDS(m_prCPCutoffScale, -12800, 12800);
}

CSourceEG::CSourceEG()
{
    Init();
}

void CSourceEG::Init()
{
    m_stAttack = 0;
    m_stDecay = 0;
    m_pcSustain = 1000;
    m_stRelease = 0;
    m_trVelAttackScale = 0;
    m_trKeyDecayScale = 0;
    m_sScale = 0;
    m_stDelay = 0;
    m_stHold = 0;
    m_trKeyHoldScale = 0;
    m_prCutoffScale = 0;
}

void CSourceEG::SetSampleRate(int32_t lChange)
{
    if (lChange > 0) {
        m_stAttack <<= lChange;
        m_stDecay <<= lChange;
        m_stRelease <<= lChange;
    } else {
        m_stAttack >>= -lChange;
        m_stDecay >>= -lChange;
        m_stRelease >>= -lChange;
    }
}

void CSourceEG::Verify()
{
    FORCEBOUNDS(m_stAttack, 0, 1764000);
    FORCEBOUNDS(m_stDecay, 0, 1764000);
    FORCEBOUNDS(m_pcSustain, 0, 1000);
    FORCEBOUNDS(m_stRelease, 0, 1764000);
    FORCEBOUNDS(m_sScale, -1200, 1200);
    FORCEBOUNDS(m_trKeyDecayScale, -12000, 12000);
    FORCEBOUNDS(m_trVelAttackScale, -12000, 12000);
    FORCEBOUNDS(m_trKeyHoldScale, -12000, 12000);
    FORCEBOUNDS(m_prCutoffScale, -12800, 12800);
}

CSourceFilter::CSourceFilter()
{
    Init(22050);
}

void CSourceFilter::Init(uint32_t dwSampleRate)
{
    double fSampleRate = (double)dwSampleRate;
    fSampleRate /= 440.0;
    fSampleRate = log(fSampleRate) / log(2.0);
    fSampleRate *= 1200.0;
    fSampleRate += 6900.0;
    m_prSampleRate = (PRELS)fSampleRate;
    m_prCutoff = (PRELS)0x7FFF;
    m_vrQ = 0;
    m_prVelScale = 0;
    m_prCutoffSRAdjust = 0;
    m_iQIndex = 0;
    m_prKeyScale = 0;
}

void CSourceFilter::SetSampleRate(int32_t lChange)
{
    if (lChange > 0)
        m_prSampleRate = (PRELS)(m_prSampleRate + (1200 << (lChange - 1)));
    else
        m_prSampleRate = (PRELS)(m_prSampleRate - (1200 << ((-lChange) - 1)));
    m_prCutoffSRAdjust = (PRELS)(10688 - m_prSampleRate + m_prCutoff); // FILTER_FREQ_RANGE
}

void CSourceFilter::Verify()
{
    if (m_prCutoff == 0x7FFF) {
        m_vrQ = 0;
        m_prVelScale = 0;
    } else {
        FORCEBOUNDS(m_prCutoff, 5535, 11921);
        FORCEBOUNDS(m_vrQ, 0, 225);
        FORCEBOUNDS(m_prVelScale, -12800, 12800);
    }
}

CSourceArticulation::CSourceArticulation()
{
    m_wUsageCount = 0;
    m_sDefaultPan = 0;
    m_dwSampleRate = 22050;
    m_PitchEG.m_sScale = 0;
}

void CSourceArticulation::Init(uint32_t dwSampleRate)
{
    m_dwSampleRate = dwSampleRate;
    m_LFO.Init(dwSampleRate);
    m_PitchEG.Init();
    m_VolumeEG.Init();
    m_LFO2.Init(dwSampleRate);
    m_Filter.Init(dwSampleRate);
}

void CSourceArticulation::SetSampleRate(uint32_t dwSampleRate)
{
    if (dwSampleRate != m_dwSampleRate) {
        int32_t lChange;
        if (dwSampleRate > (m_dwSampleRate * 2))
            lChange = 2;
        else if (dwSampleRate > m_dwSampleRate)
            lChange = 1;
        else if ((dwSampleRate * 2) < m_dwSampleRate)
            lChange = -2;
        else
            lChange = -1;
        m_dwSampleRate = dwSampleRate;
        m_LFO.SetSampleRate(lChange);
        m_PitchEG.SetSampleRate(lChange);
        m_VolumeEG.SetSampleRate(lChange);
        m_LFO2.SetSampleRate(lChange);
        m_Filter.SetSampleRate(lChange);
    }
}

void CSourceArticulation::Verify()
{
    m_LFO.Verify();
    m_PitchEG.Verify();
    m_VolumeEG.Verify();
    m_LFO2.Verify();
    m_Filter.Verify();
}

void CSourceArticulation::AddRef()
{
    m_wUsageCount++;
}

void CSourceArticulation::Release()
{
    m_wUsageCount--;
    if (m_wUsageCount == 0)
        delete this;
}

CSourceSample::CSourceSample()
{
    m_pWave = nullptr;
    m_dwLoopStart = 0;
    m_dwLoopEnd = 1;
    m_dwLoopType = WLOOP_TYPE_FORWARD;
    m_dwSampleLength = 0;
    m_prFineTune = 0;
    m_dwSampleRate = 22050;
    m_bMIDIRootKey = 60;
    m_bOneShot = 1;
    m_bSampleType = 0;
    m_dwID = 0;
}

CSourceSample::~CSourceSample()
{
    if (m_pWave != nullptr)
        m_pWave->Release();
}

void CSourceSample::Verify()
{
    if (m_pWave != nullptr) {
        FORCEBOUNDS(m_dwSampleLength, 0u, m_pWave->m_dwSampleLength);
        FORCEBOUNDS(m_dwLoopEnd, 1u, m_dwSampleLength);
        FORCEBOUNDS(m_dwLoopStart, 0u, m_dwLoopEnd);
        if ((m_dwLoopEnd - m_dwLoopStart) < 6)
            m_bOneShot = 1;
    }
    FORCEBOUNDS(m_dwSampleRate, 3000u, 200000u);
    if (m_bMIDIRootKey > 127)
        m_bMIDIRootKey = 127;
    FORCEBOUNDS(m_prFineTune, -1200, 1200);
}

// the wave carries one extra sample for interpolation. a one-shot zeroes it, a looped
// sample gets a copy of the loop start so interpolating past the loop end wraps.
int CSourceSample::CopyFromWave()
{
    if (m_pWave == nullptr)
        return 0;
    m_dwSampleLength = m_pWave->m_dwSampleLength;
    m_dwSampleRate = m_pWave->m_dwSampleRate;
    m_bSampleType = m_pWave->m_bSampleType;
    if (m_bOneShot) {
        m_dwSampleLength--;
        if (m_pWave->m_bSampleType & SFORMAT_16)
            m_pWave->m_pnWave[m_dwSampleLength] = 0;
        else
            ((char*)m_pWave->m_pnWave)[m_dwSampleLength] = 0;
    } else {
        if (m_dwLoopStart >= m_dwSampleLength)
            m_dwLoopStart = 0;
        if (m_pWave->m_bSampleType & SFORMAT_16)
            m_pWave->m_pnWave[m_dwSampleLength - 1] = m_pWave->m_pnWave[m_dwLoopStart];
        else
            ((char*)m_pWave->m_pnWave)[m_dwSampleLength - 1] = ((char*)m_pWave->m_pnWave)[m_dwLoopStart];
    }
    Verify();
    return 1;
}

CWave::CWave()
{
    m_pnWave = nullptr;
    m_dwSampleRate = 22050;
    m_bSampleType = SFORMAT_16;
    m_dwSampleLength = 0;
    m_wUsageCount = 0;
    m_dwID = 0;
    m_wPlayCount = 0;
}

CWave::~CWave() {}

void CWave::PlayOn()
{
    m_wPlayCount++;
    AddRef();
}

void CWave::PlayOff()
{
    m_wPlayCount--;
    Release();
}

void CWave::AddRef()
{
    m_wUsageCount++;
}

void CWave::Release()
{
    m_wUsageCount--;
    if (m_wUsageCount == 0)
        delete this;
}

CSourceRegion::CSourceRegion()
{
    m_pArticulation = nullptr;
    m_vrAttenuation = 0;
    m_prTuning = 0;
    m_bKeyHigh = 127;
    m_bKeyLow = 0;
    m_bGroup = 0;
    m_bAllowOverlap = 0;
    m_bVelocityHigh = 127;
    m_bVelocityLow = 0;
    m_dwChannel = 0;
    m_sWaveLinkOptions = 0;
}

CSourceRegion::~CSourceRegion()
{
    if (m_pArticulation)
        m_pArticulation->Release();
}

void CSourceRegion::SetSampleRate(uint32_t dwSampleRate)
{
    if (m_pArticulation != nullptr)
        m_pArticulation->SetSampleRate(dwSampleRate);
}

CInstrument::CInstrument()
{
    m_dwProgram = 0;
}

CInstrument::~CInstrument()
{
    while (!m_RegionList.IsEmpty())
        delete m_RegionList.RemoveHead();
}

void CInstrument::SetSampleRate(uint32_t dwSampleRate)
{
    for (CSourceRegion* pRegion = m_RegionList.GetHead(); pRegion; pRegion = pRegion->GetNext())
        pRegion->SetSampleRate(dwSampleRate);
}

CSourceRegion* CInstrument::ScanForRegion(uint32_t dwNoteValue, uint32_t dwVelocity, CSourceRegion* pRegion)
{
    if (pRegion == nullptr)
        pRegion = m_RegionList.GetHead();
    else
        pRegion = pRegion->GetNext();
    for (; pRegion; pRegion = pRegion->GetNext()) {
        if (dwNoteValue >= pRegion->m_bKeyLow && dwNoteValue <= pRegion->m_bKeyHigh &&
            dwVelocity >= pRegion->m_bVelocityLow && dwVelocity <= pRegion->m_bVelocityHigh)
            break;
    }
    return pRegion;
}

CInstManager::CInstManager()
{
    m_dwSampleRate = 22050;
    m_dwSynthMemUse = 0;
}

CInstManager::~CInstManager()
{
    for (int dwIndex = 0; dwIndex < INSTRUMENT_HASH_SIZE; dwIndex++) {
        while (!m_InstrumentList[dwIndex].IsEmpty())
            delete m_InstrumentList[dwIndex].RemoveHead();
    }
    for (int dwIndex = 0; dwIndex < WAVE_HASH_SIZE; dwIndex++) {
        while (!m_WavePool[dwIndex].IsEmpty())
            m_WavePool[dwIndex].RemoveHead()->Release();
    }
    while (!m_FreeWavePool.IsEmpty())
        m_FreeWavePool.RemoveHead()->Release();
}

void CInstManager::SetSampleRate(uint32_t dwSampleRate)
{
    m_dwSampleRate = dwSampleRate;
    for (int dwIndex = 0; dwIndex < INSTRUMENT_HASH_SIZE; dwIndex++) {
        for (CInstrument* pInstrument = m_InstrumentList[dwIndex].GetHead(); pInstrument != nullptr;
             pInstrument = pInstrument->GetNext())
            pInstrument->SetSampleRate(dwSampleRate);
    }
}

CInstrument* CInstManager::GetInstrument(uint32_t dwProgram, uint32_t dwKey, uint32_t dwVelocity)
{
    CInstrument* pInstrument = m_InstrumentList[dwProgram % INSTRUMENT_HASH_SIZE].GetHead();
    for (; pInstrument != nullptr; pInstrument = pInstrument->GetNext()) {
        if (pInstrument->m_dwProgram == dwProgram && pInstrument->ScanForRegion(dwKey, dwVelocity, nullptr) != nullptr)
            break;
    }
    return pInstrument;
}

// player extension, not in wdmaud: a drum kit of the program's number in any bank, or
// else any drum kit, for sound sets that keep their kits outside the GM drum bank
CInstrument* CInstManager::GetAnyDrumKit(uint32_t dwProgram, uint32_t dwKey, uint32_t dwVelocity)
{
    CInstrument* pAny = nullptr;
    for (int nList = 0; nList < INSTRUMENT_HASH_SIZE; nList++) {
        for (CInstrument* pInstrument = m_InstrumentList[nList].GetHead(); pInstrument != nullptr;
             pInstrument = pInstrument->GetNext()) {
            if (!(pInstrument->m_dwProgram & F_INSTRUMENT_DRUMS) ||
                pInstrument->ScanForRegion(dwKey, dwVelocity, nullptr) == nullptr)
                continue;
            if ((pInstrument->m_dwProgram & 0x7F) == (dwProgram & 0x7F))
                return pInstrument;
            if (pAny == nullptr)
                pAny = pInstrument;
        }
    }
    return pAny;
}

// wdmaud adds an upper bound the dmsynth version lacks: dwMaxSeconds worth of samples
// (40 s for envelope times, 10 s for the LFO delay).
static STIME TimeCents2Samples(int32_t tcTime, uint32_t dwSampleRate, int32_t dwMaxSeconds)
{
    if (tcTime == (int32_t)0x80000000)
        return 0;
    double flTemp = pow(2.0, (double)tcTime / 78643200.0) * (double)dwSampleRate; // 65536 * 1200
    int64_t stMax = (int64_t)dwMaxSeconds * dwSampleRate;
    int64_t stTime = (int64_t)flTemp;
    return stTime <= stMax ? stTime : stMax;
}

// wdmaud only implements the DLS level 1 subset of connections for the new
// (INSTRUMENT2) format and ignores the old DMUS_ARTICPARAMS format entirely: with
// fNewFormat clear nothing is downloaded and the defaults from Init() stay.
int32_t CSourceArticulation::Download(DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], uint32_t dwIndex,
                                      uint32_t dwSampleRate, int fNewFormat)
{
    if (fNewFormat) {
        DMUS_ARTICULATION2* pdmArtic = (DMUS_ARTICULATION2*)pvOffsetTable[dwIndex];
        while (pdmArtic) {
            if (pdmArtic->ulArtIdx) {
                if (pdmArtic->ulArtIdx >= pInfo->dwNumOffsetTableEntries)
                    return (int32_t)0x88781226; // DMUS_E_BADARTICULATION
                CONNECTIONLIST* pConnectionList = (CONNECTIONLIST*)pvOffsetTable[pdmArtic->ulArtIdx];
                // wdmaud steps through the connections at a fixed sizeof(CONNECTIONLIST)
                // offset and ignores the list's cbSize
                CONNECTION* pConnection = (CONNECTION*)((BYTE*)pConnectionList + sizeof(CONNECTIONLIST));
                for (ULONG dwIndexX = 0; dwIndexX < pConnectionList->cConnections; dwIndexX++, pConnection++) {
                    // lScale's high word holds the value in natural units for the
                    // connections that just take a copy of it
                    int16_t sHigh = (int16_t)(pConnection->lScale >> 16);
                    switch (pConnection->usSource) {
                    case CONN_SRC_NONE:
                        switch (pConnection->usDestination) {
                        case CONN_DST_PAN:
                            m_sDefaultPan = (int16_t)((pConnection->lScale >> 12) / 125);
                            break;
                        case CONN_DST_LFO_FREQUENCY:
                            m_LFO.m_pfFrequency =
                                (PFRACT)(int64_t)(pow(2.0, ((double)pConnection->lScale * (1.0 / 65536.0) - 6900.0) /
                                                               1200.0) *
                                                  7381975040.0 / (double)dwSampleRate); // 440*256*16*4096
                            break;
                        case CONN_DST_LFO_STARTDELAY:
                            m_LFO.m_stDelay = TimeCents2Samples(pConnection->lScale, dwSampleRate, 10);
                            break;
                        case CONN_DST_EG1_ATTACKTIME:
                            m_VolumeEG.m_stAttack = TimeCents2Samples(pConnection->lScale, dwSampleRate, 40);
                            break;
                        case CONN_DST_EG1_DECAYTIME:
                            m_VolumeEG.m_stDecay = TimeCents2Samples(pConnection->lScale, dwSampleRate, 40);
                            break;
                        case CONN_DST_EG1_RELEASETIME:
                            m_VolumeEG.m_stRelease = TimeCents2Samples(pConnection->lScale, dwSampleRate, 40);
                            break;
                        case CONN_DST_EG1_SUSTAINLEVEL:
                            m_VolumeEG.m_pcSustain = sHigh;
                            break;
                        case CONN_DST_EG2_ATTACKTIME:
                            m_PitchEG.m_stAttack = TimeCents2Samples(pConnection->lScale, dwSampleRate, 40);
                            break;
                        case CONN_DST_EG2_DECAYTIME:
                            m_PitchEG.m_stDecay = TimeCents2Samples(pConnection->lScale, dwSampleRate, 40);
                            break;
                        case CONN_DST_EG2_RELEASETIME:
                            m_PitchEG.m_stRelease = TimeCents2Samples(pConnection->lScale, dwSampleRate, 40);
                            break;
                        case CONN_DST_EG2_SUSTAINLEVEL:
                            m_PitchEG.m_pcSustain = sHigh;
                            break;
                        }
                        break;
                    case CONN_SRC_LFO:
                        if (pConnection->usControl == CONN_SRC_NONE) {
                            if (pConnection->usDestination == CONN_DST_ATTENUATION)
                                m_LFO.m_vrVolumeScale = (VRELS)(((uint32_t)pConnection->lScale * 10u) >> 16);
                            else if (pConnection->usDestination == CONN_DST_PITCH)
                                m_LFO.m_prPitchScale = sHigh;
                        } else if (pConnection->usControl == CONN_SRC_CC1) {
                            if (pConnection->usDestination == CONN_DST_ATTENUATION)
                                m_LFO.m_vrMWVolumeScale = (VRELS)(((uint32_t)pConnection->lScale * 10u) >> 16);
                            else if (pConnection->usDestination == CONN_DST_PITCH)
                                m_LFO.m_prMWPitchScale = sHigh;
                        }
                        break;
                    case CONN_SRC_KEYONVELOCITY:
                        if (pConnection->usDestination == CONN_DST_EG1_ATTACKTIME)
                            m_VolumeEG.m_trVelAttackScale = sHigh;
                        else if (pConnection->usDestination == CONN_DST_EG2_ATTACKTIME)
                            m_PitchEG.m_trVelAttackScale = sHigh;
                        break;
                    case CONN_SRC_KEYNUMBER:
                        if (pConnection->usDestination == CONN_DST_EG1_DECAYTIME)
                            m_VolumeEG.m_trKeyDecayScale = sHigh;
                        else if (pConnection->usDestination == CONN_DST_EG2_DECAYTIME)
                            m_PitchEG.m_trKeyDecayScale = sHigh;
                        break;
                    case CONN_SRC_EG2:
                        if (pConnection->usDestination == CONN_DST_PITCH)
                            m_PitchEG.m_sScale = sHigh;
                        break;
                    }
                }
            }
            if (pdmArtic->ulNextArtIdx) {
                if (pdmArtic->ulNextArtIdx >= pInfo->dwNumOffsetTableEntries)
                    return (int32_t)0x88781226;
                pdmArtic = (DMUS_ARTICULATION2*)pvOffsetTable[pdmArtic->ulNextArtIdx];
            } else {
                pdmArtic = nullptr;
            }
        }
    }
    Verify();
    return 0;
}

int32_t CSourceRegion::Download(DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], uint32_t* pdwRegionIX,
                                uint32_t dwSampleRate, int fNewFormat)
{
    DMUS_REGION* pdmRegion = (DMUS_REGION*)pvOffsetTable[*pdwRegionIX];
    *pdwRegionIX = pdmRegion->ulNextRegionIdx;
    pdmRegion->ulNextRegionIdx = 0; // break loops

    m_bKeyHigh = (uint8_t)pdmRegion->RangeKey.usHigh;
    m_bKeyLow = (uint8_t)pdmRegion->RangeKey.usLow;
    m_bVelocityHigh = (uint8_t)pdmRegion->RangeVelocity.usHigh;
    m_bVelocityLow = (uint8_t)pdmRegion->RangeVelocity.usLow;
    // DLS Designer writes 0..0 velocity ranges; treat that as the full range
    if (m_bVelocityHigh == 0 && m_bVelocityLow == 0)
        m_bVelocityHigh = 127;
    m_bAllowOverlap = (pdmRegion->fusOptions & F_RGN_OPTION_SELFNONEXCLUSIVE) ? 1 : 0;
    m_bGroup = (uint8_t)pdmRegion->usKeyGroup;

    m_vrAttenuation = (VRELS)(((uint32_t)pdmRegion->WSMP.lAttenuation * 10u) >> 16);
    m_Sample.m_prFineTune = pdmRegion->WSMP.sFineTune;
    m_Sample.m_bMIDIRootKey = (uint8_t)pdmRegion->WSMP.usUnityNote;
    if (pdmRegion->WSMP.cSampleLoops == 0) {
        m_Sample.m_bOneShot = 1;
    } else {
        m_Sample.m_dwLoopStart = pdmRegion->WLOOP[0].ulStart;
        m_Sample.m_dwLoopEnd = m_Sample.m_dwLoopStart + pdmRegion->WLOOP[0].ulLength;
        m_Sample.m_bOneShot = 0;
        m_Sample.m_dwLoopType = pdmRegion->WLOOP[0].ulType;
    }
    m_Sample.m_dwSampleRate = dwSampleRate;
    m_sWaveLinkOptions = (int16_t)pdmRegion->WaveLink.fusOptions;
    m_dwChannel = pdmRegion->WaveLink.ulChannel;
    if (m_dwChannel != WAVELINK_CHANNEL_LEFT && !IsMultiChannel())
        return (int32_t)0x88781225; // DMUS_E_NOTMONO
    m_Sample.m_dwID = pdmRegion->WaveLink.ulTableIndex;

    if (pdmRegion->ulRegionArtIdx) {
        if (pdmRegion->ulRegionArtIdx >= pInfo->dwNumOffsetTableEntries)
            return (int32_t)0x88781226;
        CSourceArticulation* pArticulation = new CSourceArticulation;
        pArticulation->Init(dwSampleRate);
        int32_t hr = pArticulation->Download(pInfo, pvOffsetTable, pdmRegion->ulRegionArtIdx, dwSampleRate, fNewFormat);
        if (hr < 0) {
            delete pArticulation;
            return hr;
        }
        m_pArticulation = pArticulation;
        m_pArticulation->AddRef();
    }
    return 0;
}

int32_t CInstManager::DownloadInstrument(void** phDownload, DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[],
                                         void* pvData, int fNewFormat)
{
    DMUS_INSTRUMENT* pdmInstrument = (DMUS_INSTRUMENT*)pvData;
    CInstrument* pInstrument = new CInstrument;
    pInstrument->m_dwProgram = pdmInstrument->ulPatch;
    uint32_t dwRegionIX = pdmInstrument->ulFirstRegionIdx;
    pdmInstrument->ulFirstRegionIdx = 0;
    while (dwRegionIX) {
        if (dwRegionIX >= pInfo->dwNumOffsetTableEntries) {
            delete pInstrument;
            return (int32_t)0x88781227; // DMUS_E_BADINSTRUMENT
        }
        CSourceRegion* pRegion = new CSourceRegion;
        // AddHead: the region list ends up in reverse file order, and ScanForRegion
        // walks it front to back
        pInstrument->m_RegionList.AddHead(pRegion);
        int32_t hr = pRegion->Download(pInfo, pvOffsetTable, &dwRegionIX, m_dwSampleRate, fNewFormat);
        if (hr < 0) {
            delete pInstrument;
            return hr;
        }
        for (CWave* pWave = m_WavePool[pRegion->m_Sample.m_dwID % WAVE_HASH_SIZE].GetHead(); pWave;
             pWave = pWave->GetNext()) {
            if (pRegion->m_Sample.m_dwID == pWave->m_dwID) {
                pRegion->m_Sample.m_pWave = pWave;
                pWave->AddRef();
                pRegion->m_Sample.CopyFromWave();
                break;
            }
        }
    }
    if (pdmInstrument->ulGlobalArtIdx) {
        if (pdmInstrument->ulGlobalArtIdx >= pInfo->dwNumOffsetTableEntries) {
            delete pInstrument;
            return (int32_t)0x88781226;
        }
        CSourceArticulation* pArticulation = new CSourceArticulation;
        pArticulation->Init(m_dwSampleRate);
        int32_t hr = pArticulation->Download(pInfo, pvOffsetTable, pdmInstrument->ulGlobalArtIdx, m_dwSampleRate,
                                             fNewFormat);
        if (hr < 0) {
            delete pInstrument;
            delete pArticulation;
            return hr;
        }
        for (CSourceRegion* pr = pInstrument->m_RegionList.GetHead(); pr != nullptr; pr = pr->GetNext()) {
            if (pr->m_pArticulation == nullptr) {
                pr->m_pArticulation = pArticulation;
                pArticulation->AddRef();
            }
        }
        if (!pArticulation->m_wUsageCount)
            delete pArticulation;
    } else if (!m_fDefaultArticulation) {
        for (CSourceRegion* pr = pInstrument->m_RegionList.GetHead(); pr != nullptr; pr = pr->GetNext()) {
            if (pr->m_pArticulation == nullptr) {
                delete pInstrument;
                return (int32_t)0x88781229; // DMUS_E_NOARTICULATION
            }
        }
    } else {
        // player extension, not in wdmaud: regions without an articulation get the defaults
        // every articulation starts from, which an articulation without connections would also
        // get, instead of failing the whole sound set
        CSourceArticulation* pArticulation = nullptr;
        for (CSourceRegion* pr = pInstrument->m_RegionList.GetHead(); pr != nullptr; pr = pr->GetNext()) {
            if (pr->m_pArticulation == nullptr) {
                if (pArticulation == nullptr) {
                    pArticulation = new CSourceArticulation;
                    pArticulation->Init(m_dwSampleRate);
                    pArticulation->Verify();
                }
                pr->m_pArticulation = pArticulation;
                pArticulation->AddRef();
            }
        }
    }
    if (pdmInstrument->ulFlags & DMUS_INSTRUMENT_GM_INSTRUMENT)
        m_InstrumentList[pInstrument->m_dwProgram % INSTRUMENT_HASH_SIZE].AddTail(pInstrument);
    else
        m_InstrumentList[pInstrument->m_dwProgram % INSTRUMENT_HASH_SIZE].AddHead(pInstrument);
    *phDownload = pInstrument;
    return 0;
}

int32_t CInstManager::DownloadWave(void** phDownload, DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], void* pvData)
{
    DMUS_WAVE* pdmWave = (DMUS_WAVE*)pvData;
    if (pdmWave->WaveformatEx.wFormatTag != WAVE_FORMAT_PCM)
        return (int32_t)0x8878122A; // DMUS_E_NOTPCM
    if (pdmWave->WaveformatEx.nChannels != 1)
        return (int32_t)0x88781225;
    if (pdmWave->ulWaveDataIdx >= pInfo->dwNumOffsetTableEntries)
        return (int32_t)0x8878122B; // DMUS_E_BADWAVE
    CWave* pWave = new CWave;
    DMUS_WAVEDATA* pdmWaveData = (DMUS_WAVEDATA*)pvOffsetTable[pdmWave->ulWaveDataIdx];
    pWave->m_dwID = pInfo->dwDLId;
    pWave->m_dwSampleLength = pdmWaveData->cbSize;
    pWave->m_pnWave = (int16_t*)&pdmWaveData->byData[0];
    pWave->m_dwSampleRate = pdmWave->WaveformatEx.nSamplesPerSec;
    if (pdmWave->WaveformatEx.wBitsPerSample == 8) {
        pWave->m_bSampleType = SFORMAT_8;
        // unsigned 8 bit pcm to signed, in place
        char* pData = (char*)&pdmWaveData->byData[0];
        for (uint32_t dwX = 0; dwX < pWave->m_dwSampleLength; dwX++)
            pData[dwX] = (char)(pData[dwX] + 0x80);
    } else if (pdmWave->WaveformatEx.wBitsPerSample == 16) {
        pWave->m_dwSampleLength >>= 1;
        pWave->m_bSampleType = SFORMAT_16;
    } else {
        delete pWave;
        return (int32_t)0x8878122B;
    }
    pWave->m_dwSampleLength++; // the extra interpolation sample, see CopyFromWave
    m_WavePool[pWave->m_dwID % WAVE_HASH_SIZE].AddHead(pWave);
    *phDownload = pWave;
    pWave->AddRef();
    m_dwSynthMemUse += (pWave->m_bSampleType == SFORMAT_16) ? pWave->m_dwSampleLength << 1 : pWave->m_dwSampleLength;
    return 0;
}

int32_t CInstManager::Download(void** phDownload, void* pvData, int* pbFree)
{
    if (pvData == nullptr)
        return (int32_t)0x80004003; // E_POINTER
    int32_t hr = (int32_t)0x8878112D; // DMUS_E_UNKNOWNDOWNLOAD
    DMUS_DOWNLOADINFO* pInfo = (DMUS_DOWNLOADINFO*)pvData;
    DMUS_OFFSETTABLE* pOffsetTable = (DMUS_OFFSETTABLE*)((BYTE*)pvData + sizeof(DMUS_DOWNLOADINFO));
    char* pcData = (char*)pvData;
    void** ppvOffsetTable = new void*[pInfo->dwNumOffsetTableEntries ? pInfo->dwNumOffsetTableEntries : 1];
    for (uint32_t dwIndex = 0; dwIndex < pInfo->dwNumOffsetTableEntries; dwIndex++) {
        if (pOffsetTable->ulOffsetTable[dwIndex] >= pInfo->cbSize) {
            delete[] ppvOffsetTable;
            return (int32_t)0x8878122C; // DMUS_E_BADOFFSETTABLE
        }
        ppvOffsetTable[dwIndex] = &pcData[pOffsetTable->ulOffsetTable[dwIndex]];
    }
    switch (pInfo->dwDLType) {
    case DMUS_DOWNLOADINFO_INSTRUMENT:
        *pbFree = 1;
        hr = DownloadInstrument(phDownload, pInfo, ppvOffsetTable, ppvOffsetTable[0], 0);
        break;
    case DMUS_DOWNLOADINFO_INSTRUMENT2:
        *pbFree = 1;
        hr = DownloadInstrument(phDownload, pInfo, ppvOffsetTable, ppvOffsetTable[0], 1);
        break;
    case DMUS_DOWNLOADINFO_WAVE:
        *pbFree = 0;
        hr = DownloadWave(phDownload, pInfo, ppvOffsetTable, ppvOffsetTable[0]);
        break;
    }
    delete[] ppvOffsetTable;
    return hr;
}
