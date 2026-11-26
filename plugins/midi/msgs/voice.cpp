// voices, envelopes, LFOs and the sample engine (dmsynth voice.cpp), checked against
// wdmaud.drv: CVoice::Mix 180028ef0, StartVoice 1800297f8, GetNewVolume 180028330,
// GetNewPitch 18002821c, CDigitalAudio::Mix 180028818, StartVoice 180029688,
// CVoiceEG::GetLevel 180028010, StartVoice 180029de4, CVoiceLFO 180029f30/1800281d4.

#include <math.h>
#include <stdlib.h>

#include <windows.h>

#include "synth.h"

// m_pfBasePitch * PRELToPFRACT(...) is a plain 32-bit int multiply in wdmaud and can
// wrap for extreme pitches; do the multiply unsigned to get the same bits without UB.
static PFRACT PitchProduct(PFRACT pfBase, PFRACT pfScale)
{
    return (PFRACT)((uint32_t)pfBase * (uint32_t)pfScale) >> 12;
}

CVoiceLFO::CVoiceLFO()
{
    m_pModWheelIn = nullptr;
    m_pPressureIn = nullptr;
    m_bEnable = 1;
    m_stStartTime = 0;
    m_stRepeatTime = 0;
}

int16_t CVoiceLFO::m_snSineTable[256];

void CVoiceLFO::Init()
{
    for (int lIndex = 0; lIndex < 256; lIndex++) {
        double flTemp = lIndex;
        flTemp *= 6.283185307;
        flTemp /= 256.0;
        flTemp = sin(flTemp);
        flTemp *= 100.0;
        m_snSineTable[lIndex] = (int16_t)flTemp;
    }
}

STIME CVoiceLFO::StartVoice(CSourceLFO* pSource, STIME stStartTime, CModWheelIn* pModWheelIn,
                            CPressureIn* pPressureIn)
{
    m_bEnable = 1;
    m_pModWheelIn = pModWheelIn;
    m_pPressureIn = pPressureIn;
    m_Source = *pSource;
    m_stStartTime = stStartTime;
    if (m_Source.m_prMWPitchScale == 0 && m_Source.m_vrMWVolumeScale == 0 && m_Source.m_prPitchScale == 0 &&
        m_Source.m_vrVolumeScale == 0)
        m_stRepeatTime = 44100;
    else
        m_stRepeatTime = 2097152 / m_Source.m_pfFrequency; // 1/8 cycle (256*4096*16 / 8)
    return m_stRepeatTime;
}

int32_t CVoiceLFO::GetLevel(STIME stTime, STIME* pstNextTime)
{
    if (!m_bEnable)
        return 0;
    stTime -= (m_stStartTime + m_Source.m_stDelay);
    if (stTime < 0) {
        *pstNextTime = -stTime;
        return 0;
    }
    *pstNextTime = m_stRepeatTime;
    // wdmaud multiplies in 32 bits; bits 16..23 of the product are the same either way
    uint32_t uPhase = (uint32_t)stTime * (uint32_t)m_Source.m_pfFrequency;
    return m_snSineTable[(uint8_t)(uPhase >> 16)];
}

VREL CVoiceLFO::GetVolume(STIME stTime, STIME* pstNextTime)
{
    if (!m_bEnable)
        return 0;
    VREL vrCPVolume = (VREL)m_pPressureIn->GetPressure(stTime);
    vrCPVolume *= m_Source.m_vrCPVolumeScale;
    vrCPVolume /= 127;
    VREL vrMWVolume = (VREL)m_pModWheelIn->GetModulation(stTime);
    vrMWVolume *= m_Source.m_vrMWVolumeScale;
    vrMWVolume /= 127;
    VREL vrVolume = vrMWVolume;
    vrVolume += vrCPVolume;
    vrVolume += m_Source.m_vrVolumeScale;
    vrVolume *= GetLevel(stTime, pstNextTime);
    vrVolume /= 100;
    return vrVolume;
}

PREL CVoiceLFO::GetPitch(STIME stTime, STIME* pstNextTime)
{
    if (!m_bEnable)
        return 0;
    PREL prCPPitch = (PREL)m_pPressureIn->GetPressure(stTime);
    prCPPitch *= m_Source.m_prCPPitchScale;
    prCPPitch /= 127;
    PREL prMWPitch = (PREL)m_pModWheelIn->GetModulation(stTime);
    prMWPitch *= m_Source.m_prMWPitchScale;
    prMWPitch /= 127;
    PREL prPitch = prMWPitch;
    prPitch += prCPPitch;
    prPitch += m_Source.m_prPitchScale;
    prPitch *= GetLevel(stTime, pstNextTime);
    prPitch /= 100;
    return prPitch;
}

CVoiceEG::CVoiceEG()
{
    m_stStopTime = 0;
    m_stStartTime = 0;
    m_bEnable = 1;
}

int16_t CVoiceEG::m_snAttackTable[201];

void CVoiceEG::Init()
{
    m_snAttackTable[0] = 0;
    for (int lV = 1; lV <= 200; lV++) {
        double flTemp = lV;
        flTemp /= 200.0;
        flTemp *= flTemp;
        flTemp = log10(flTemp);
        flTemp *= 10000.0;
        flTemp /= 96.0;
        flTemp += 1000.0;
        m_snAttackTable[lV] = (int16_t)flTemp;
    }
}

void CVoiceEG::StopVoice(STIME stTime)
{
    if (m_bEnable) {
        // scale the release by the level at the moment of release
        m_Source.m_stRelease = (int64_t)GetLevel(stTime, &m_stStopTime, 1) * m_Source.m_stRelease / 1000;
    }
    m_stStopTime = stTime;
}

void CVoiceEG::QuickStopVoice(STIME stTime, uint32_t dwSampleRate)
{
    if (m_bEnable) {
        m_Source.m_stRelease = (int64_t)GetLevel(stTime, &m_stStopTime, 1) * m_Source.m_stRelease / 1000;
        dwSampleRate /= 70; // release over at most ~14 ms
        if (m_Source.m_stRelease > (int64_t)dwSampleRate)
            m_Source.m_stRelease = dwSampleRate;
    }
    m_stStopTime = stTime;
}

STIME CVoiceEG::StartVoice(CSourceEG* pSource, STIME stStartTime, uint16_t nKey, uint16_t nVelocity,
                           STIME stMinAttack)
{
    m_bEnable = 1;
    m_stStartTime = stStartTime;
    m_stStopTime = 0x7fffffffffffffff;
    m_Source = *pSource;
    STIME stAttack = m_Source.m_stAttack;
    if (stAttack < stMinAttack)
        stAttack = stMinAttack;
    if (m_Source.m_stRelease < stMinAttack)
        m_Source.m_stRelease = stMinAttack;
    m_Source.m_stAttack = stAttack * CDigitalAudio::PRELToPFRACT(nVelocity * m_Source.m_trVelAttackScale / 127) / 4096;
    int64_t pfKeyScale = CDigitalAudio::PRELToPFRACT(nKey * m_Source.m_trKeyDecayScale / 127);
    m_Source.m_stHold = m_Source.m_stHold * pfKeyScale / 4096;
    m_Source.m_stDecay = pfKeyScale * m_Source.m_stDecay / 4096 * (1000 - m_Source.m_pcSustain) / 1000;
    if (m_Source.m_stDelay)
        return m_Source.m_stDelay;
    return m_Source.m_stAttack;
}

// wdmaud does all of this in 64 bits; dmsynth's 32-bit attack math overflowed on long
// attacks.
int32_t CVoiceEG::GetLevel(STIME stEnd, STIME* pstNext, int fVolume)
{
    int64_t lLevel = 0;
    if (stEnd <= m_stStopTime) {
        stEnd -= m_stStartTime;
        if (stEnd < m_Source.m_stDelay) {
            lLevel = 0;
            *pstNext = m_Source.m_stDelay - stEnd;
        } else {
            stEnd -= m_Source.m_stDelay;
            if (stEnd < m_Source.m_stAttack) {
                if (m_Source.m_stAttack)
                    lLevel = 1000 * stEnd / m_Source.m_stAttack;
                else
                    lLevel = 0;
                *pstNext = m_Source.m_stAttack - stEnd;
                if (lLevel < 0)
                    lLevel = 0;
                if (lLevel > 1000)
                    lLevel = 1000;
                if (fVolume)
                    lLevel = m_snAttackTable[lLevel / 5];
            } else {
                stEnd -= m_Source.m_stAttack;
                if (stEnd < m_Source.m_stHold) {
                    lLevel = 1000;
                    *pstNext = m_Source.m_stHold - stEnd;
                    if (fVolume)
                        lLevel = m_snAttackTable[200];
                } else {
                    stEnd -= m_Source.m_stHold;
                    if (stEnd < m_Source.m_stDecay) {
                        lLevel = 1000 - stEnd * (1000 - m_Source.m_pcSustain) / m_Source.m_stDecay;
                        // next update at 1/4, 1/2 or the end of the slope, fudged by 100
                        // samples to avoid near duplicates
                        if (stEnd < ((m_Source.m_stDecay >> 2) - 100))
                            *pstNext = (m_Source.m_stDecay >> 2) - stEnd;
                        else if (stEnd < ((m_Source.m_stDecay >> 1) - 100))
                            *pstNext = (m_Source.m_stDecay >> 1) - stEnd;
                        else
                            *pstNext = m_Source.m_stDecay - stEnd;
                    } else {
                        lLevel = m_Source.m_pcSustain;
                        *pstNext = 44100;
                    }
                }
            }
        }
    } else {
        STIME stBogus;
        stEnd -= m_stStopTime;
        if (stEnd < m_Source.m_stRelease) {
            lLevel = (m_Source.m_stRelease - stEnd) * GetLevel(m_stStopTime, &stBogus, fVolume) / m_Source.m_stRelease;
            if (stEnd < ((m_Source.m_stRelease >> 2) - 100))
                *pstNext = (m_Source.m_stRelease >> 2) - stEnd;
            else if (stEnd < ((m_Source.m_stRelease >> 1) - 100))
                *pstNext = (m_Source.m_stRelease >> 1) - stEnd;
            else
                *pstNext = m_Source.m_stRelease - stEnd;
        } else {
            lLevel = 0;
            *pstNext = 0x7FFFFFFFFFFFFFFF;
        }
    }
    return (int32_t)lLevel;
}

VREL CVoiceEG::GetVolume(STIME stTime, STIME* pstNextTime)
{
    if (!m_bEnable)
        return 0;
    VREL vrLevel = GetLevel(stTime, pstNextTime, 1) * 96;
    vrLevel /= 10;
    vrLevel = vrLevel - 9600;
    return vrLevel;
}

PREL CVoiceEG::GetPitch(STIME stTime, STIME* pstNextTime)
{
    if (!m_bEnable)
        return 0;
    PREL prLevel;
    if (m_Source.m_sScale != 0) {
        prLevel = GetLevel(stTime, pstNextTime, 0);
        prLevel *= m_Source.m_sScale;
        prLevel /= 1000;
    } else {
        *pstNextTime = 44100;
        prLevel = 0;
    }
    return prLevel;
}

CDigitalAudio::CDigitalAudio()
{
    m_pSynth = nullptr;
    m_pnWave = nullptr;
    m_pfBasePitch = 0;
    m_pfLastPitch = 0;
    m_pfLastSample = 0;
    m_pfLoopEnd = 0;
    m_pfLoopStart = 0;
    m_pfSampleLength = 0;
    m_prLastPitch = 0;
    m_ullLastSample = 0;
    m_ullLoopStart = 0;
    m_ullLoopEnd = 0;
    m_ullSampleLength = 0;
    m_dwAddressUpper = 0;
    m_bOneShot = 1;
    m_fElGrande = 0;
    m_cfLastK = 0;
    m_cfLastB1 = 0;
    m_cfLastB2 = 0;
    m_lPrevSample = 0;
    m_lPrevPrevSample = 0;
}

PFRACT CDigitalAudio::m_spfCents[201];
PFRACT CDigitalAudio::m_spfSemiTones[97];
VFRACT CDigitalAudio::m_svfDbToVolume[(MAXDB - MINDB) * 10 + 1];

void CDigitalAudio::Init()
{
    for (VREL vrdB = MINDB * 10; vrdB <= MAXDB * 10; vrdB++) {
        double flTemp = vrdB;
        flTemp /= 100.0;
        flTemp = pow(10.0, flTemp);
        flTemp = pow(flTemp, 0.5);
        flTemp *= 4095.0;
        m_svfDbToVolume[vrdB - (MINDB * 10)] = (int32_t)flTemp;
    }
    for (PREL prRatio = -100; prRatio <= 100; prRatio++) {
        double flTemp = prRatio;
        flTemp /= 1200.0;
        flTemp = pow(2.0, flTemp);
        flTemp *= 4096.0;
        m_spfCents[prRatio + 100] = (int32_t)flTemp;
    }
    for (PREL prRatio = -48; prRatio <= 48; prRatio++) {
        double flTemp = prRatio;
        flTemp /= 12.0;
        flTemp = pow(2.0, flTemp);
        flTemp *= 4096.0;
        m_spfSemiTones[prRatio + 48] = (int32_t)flTemp;
    }
}

VFRACT CDigitalAudio::VRELToVFRACT(VREL vrVolume)
{
    vrVolume /= 10;
    if (vrVolume < MINDB * 10)
        vrVolume = MINDB * 10;
    else if (vrVolume >= MAXDB * 10)
        vrVolume = MAXDB * 10;
    return m_svfDbToVolume[vrVolume - MINDB * 10];
}

PFRACT CDigitalAudio::PRELToPFRACT(PREL prPitch)
{
    PFRACT pfPitch = 0;
    PREL prOctave;
    if (prPitch > 100) {
        if (prPitch > 4800)
            prPitch = 4800;
        prOctave = prPitch / 100;
        prPitch = prPitch % 100;
        pfPitch = m_spfCents[prPitch + 100];
        pfPitch <<= prOctave / 12;
        prOctave = prOctave % 12;
        pfPitch *= m_spfSemiTones[prOctave + 48];
        pfPitch >>= 12;
    } else if (prPitch < -100) {
        if (prPitch < -4800)
            prPitch = -4800;
        prOctave = prPitch / 100;
        prPitch = (-prPitch) % 100;
        pfPitch = m_spfCents[100 - prPitch];
        pfPitch >>= ((-prOctave) / 12);
        prOctave = (-prOctave) % 12;
        pfPitch *= m_spfSemiTones[48 - prOctave];
        pfPitch >>= 12;
    } else {
        pfPitch = m_spfCents[prPitch + 100];
    }
    return pfPitch;
}

void CDigitalAudio::ClearVoice()
{
    if (m_Source.m_pWave != nullptr) {
        m_Source.m_pWave->PlayOff();
        m_Source.m_pWave->Release();
        m_Source.m_pWave = nullptr;
    }
}

STIME CDigitalAudio::StartVoice(CSynth* pSynth, CSourceSample* pSample, PREL prBasePitch, int32_t lKey)
{
    m_prLastPitch = 0;
    m_lPrevSample = 0;
    m_lPrevPrevSample = 0;
    m_cfLastK = 0;
    m_cfLastB1 = 0;
    m_cfLastB2 = 0;
    // member copy without the destructor/constructor dance; the reference is taken below
    m_Source.m_pWave = pSample->m_pWave;
    m_Source.m_dwLoopStart = pSample->m_dwLoopStart;
    m_Source.m_dwLoopEnd = pSample->m_dwLoopEnd;
    m_Source.m_dwSampleLength = pSample->m_dwSampleLength;
    m_Source.m_dwSampleRate = pSample->m_dwSampleRate;
    m_Source.m_prFineTune = pSample->m_prFineTune;
    m_Source.m_dwID = pSample->m_dwID;
    m_Source.m_bSampleType = pSample->m_bSampleType;
    m_Source.m_bOneShot = pSample->m_bOneShot;
    m_Source.m_bMIDIRootKey = pSample->m_bMIDIRootKey;
    m_Source.m_dwLoopType = pSample->m_dwLoopType;
    m_pnWave = pSample->m_pWave->m_pnWave;
    m_pSynth = pSynth;
    m_bOneShot = m_Source.m_bOneShot;
    pSample->m_pWave->AddRef();
    pSample->m_pWave->PlayOn();

    prBasePitch += pSample->m_prFineTune;
    prBasePitch += ((lKey - pSample->m_bMIDIRootKey) * 100);
    // wdmaud does the rate scaling in unsigned 32 bits, so +48 semitones at 44.1k
    // doesn't go negative
    uint32_t uPitch = (uint32_t)PRELToPFRACT(prBasePitch) * pSample->m_dwSampleRate;
    m_pfBasePitch = (PFRACT)(uPitch / pSynth->m_dwSampleRate);
    m_pfLastPitch = m_pfBasePitch;
    m_fElGrande = pSample->m_dwSampleLength >= 0x80000;
    if ((pSample->m_dwLoopEnd - pSample->m_dwLoopStart) >= 0x80000)
        m_bOneShot = 1; // loops over 512k samples can't be handled
    m_ullLastSample = 0;
    m_ullLoopStart = (uint64_t)pSample->m_dwLoopStart << 12;
    m_ullLoopEnd = (uint64_t)pSample->m_dwLoopEnd << 12;
    m_ullSampleLength = (uint64_t)pSample->m_dwSampleLength << 12;
    m_pfLastSample = 0;
    m_pfLoopStart = (PFRACT)(uint32_t)m_ullLoopStart;
    m_pfLoopEnd = (PFRACT)(uint32_t)m_ullLoopEnd;
    if (m_ullLoopEnd <= m_ullLoopStart)
        m_bOneShot = 1;
    if (m_fElGrande)
        m_pfSampleLength = 0x7FFFFFFF;
    else
        m_pfSampleLength = (PFRACT)(uint32_t)m_ullSampleLength;
    return 0;
}

// samples longer than 512k overflow the 20.12 position. the mix runs on a window that
// starts at the current position or the loop start, whichever is earlier.
void CDigitalAudio::BeforeBigSampleMix()
{
    if (m_fElGrande) {
        uint64_t ullBase;
        if (m_bOneShot)
            ullBase = m_ullLastSample;
        else
            ullBase = m_ullLastSample < m_ullLoopStart ? m_ullLastSample : m_ullLoopStart;
        uint64_t ullWaveOffset = ullBase;
        uint32_t dwBase = (uint32_t)(ullBase >> 12) & 0xFFFFFFFE; // keep 8 bit data short aligned
        ullBase = (uint64_t)dwBase << 12;
        m_dwAddressUpper = dwBase;
        m_pfLastSample = (PFRACT)(uint32_t)(m_ullLastSample - ullBase);
        if ((m_ullLoopEnd - ullBase) < 0x7FFFFFFF) {
            m_pfLoopStart = (PFRACT)(uint32_t)(m_ullLoopStart - ullBase);
            m_pfLoopEnd = (PFRACT)(uint32_t)(m_ullLoopEnd - ullBase);
        } else {
            m_pfLoopStart = 0;
            m_pfLoopEnd = 0x7FFFFFFF;
        }
        ullBase = m_ullSampleLength - ullBase;
        dwBase = (uint32_t)(ullWaveOffset >> 12);
        if (ullBase > 0x7FFFFFFF)
            m_pfSampleLength = 0x7FFFFFFF;
        else
            m_pfSampleLength = (PFRACT)ullBase;
        if (m_Source.m_bSampleType & SFORMAT_8)
            dwBase >>= 1;
        m_pnWave = &m_Source.m_pWave->m_pnWave[dwBase];
    }
}

void CDigitalAudio::AfterBigSampleMix()
{
    m_pnWave = m_Source.m_pWave->m_pnWave;
    if (m_fElGrande) {
        uint64_t ullBase = m_dwAddressUpper;
        m_ullLastSample = (uint64_t)(int64_t)m_pfLastSample;
        m_ullLastSample += (ullBase << 12);
        m_dwAddressUpper = 0;
    }
}

// wdmaud only carries the interleaved 8/16-bit mixers (Mix8/Mix16). MSGS always mixes
// into one interleaved stereo buffer and gm.dls style DLS1 articulations can't enable
// the filter, so the other mixer choices never come up; they return FALSE here.
int CDigitalAudio::Mix(int16_t** ppBuffers, uint32_t dwBufferCount, uint32_t dwInterleaved, uint32_t dwLength,
                       VREL vrMaxVolumeDelta, VFRACT vfNewVolume[], VFRACT vfLastVolume[], PREL prPitch,
                       uint32_t dwIsFiltered, COEFF cfK, COEFF cfB1, COEFF cfB2)
{
    PFRACT pfDeltaPitch;
    PFRACT pfEnd;
    PFRACT pfLoopLen;
    PFRACT pfNewPitch;
    VFRACT vfDeltaVolume[MAX_DAUD_CHAN];
    uint32_t dwPeriod;
    uint32_t dwSoFar = 0;
    uint32_t dwStart = 0;
    uint32_t dwMixChoice = 0;

    if (dwLength == 0) { // attack was instant
        m_pfLastPitch = PitchProduct(m_pfBasePitch, PRELToPFRACT(prPitch));
        m_prLastPitch = prPitch;
        m_cfLastK = cfK;
        m_cfLastB1 = cfB1;
        m_cfLastB2 = cfB2;
        return 1;
    }
    if (m_Source.m_pWave == nullptr || m_Source.m_pWave->m_pnWave == nullptr)
        return 0;

    // ramp period: the bigger the volume or pitch jump, the shorter the step
    int32_t lPitchDelta = prPitch - m_prLastPitch;
    uint32_t dwMax = (uint32_t)abs(lPitchDelta) << 1;
    if (vrMaxVolumeDelta > (int32_t)dwMax)
        dwMax = (uint32_t)vrMaxVolumeDelta;
    dwMax >>= 1;
    m_prLastPitch = prPitch;
    if (dwMax > 0) {
        dwPeriod = (dwLength << 3) / dwMax;
        if (dwPeriod > 512)
            dwPeriod = 512;
        else if (dwPeriod < 1)
            dwPeriod = 1;
    } else {
        dwPeriod = 512;
    }
    dwPeriod += 3;
    dwPeriod &= 0xFFFFFFFC;

    pfNewPitch = PitchProduct(m_pfBasePitch, PRELToPFRACT(prPitch));
    // kernel32 MulDiv, same as wdmaud, so the rounding of the ramp steps matches
    pfDeltaPitch = MulDiv(pfNewPitch - m_pfLastPitch, (int32_t)(dwPeriod << 8), (int32_t)dwLength);
    if (dwInterleaved) {
        vfDeltaVolume[0] = MulDiv(vfNewVolume[0] - vfLastVolume[0], (int32_t)(dwPeriod << 8), (int32_t)dwLength);
        vfDeltaVolume[1] = MulDiv(vfNewVolume[1] - vfLastVolume[1], (int32_t)(dwPeriod << 8), (int32_t)dwLength);
    } else {
        if (dwBufferCount > MAX_DAUD_CHAN)
            dwBufferCount = MAX_DAUD_CHAN;
        for (uint32_t dwBuffers = 0; dwBuffers < dwBufferCount; dwBuffers++)
            vfDeltaVolume[dwBuffers] = MulDiv(vfNewVolume[dwBuffers] - vfLastVolume[dwBuffers],
                                              (int32_t)(dwPeriod << 8), (int32_t)dwLength);
    }

    if (dwInterleaved)
        dwMixChoice |= SPLAY_INTERLEAVED;
    dwMixChoice |= m_Source.m_bSampleType;
    if (dwIsFiltered)
        dwMixChoice |= SPLAY_FILTERED;

    for (;;) {
        if (m_fElGrande)
            BeforeBigSampleMix();
        PFRACT pfPreMix;
        if (m_bOneShot) {
            pfEnd = m_pfSampleLength;
            pfLoopLen = 0;
            pfPreMix = m_pfLastSample;
        } else {
            pfEnd = m_pfLoopEnd;
            pfLoopLen = m_pfLoopEnd - m_pfLoopStart;
            pfPreMix = 0;
            if (pfLoopLen <= pfNewPitch)
                return 0;
            if (pfLoopLen > m_pfSampleLength)
                return 0;
        }
        (void)pfPreMix; // only feeds the DX8 streaming position counter
        switch (dwMixChoice) {
        case SFORMAT_16 | SPLAY_INTERLEAVED:
            dwSoFar = Mix16(ppBuffers[0], dwLength, dwPeriod, vfDeltaVolume[0], vfDeltaVolume[1], vfLastVolume,
                            pfDeltaPitch, pfEnd, pfLoopLen);
            break;
        case SFORMAT_8 | SPLAY_INTERLEAVED:
            dwSoFar = Mix8(ppBuffers[0], dwLength, dwPeriod, vfDeltaVolume[0], vfDeltaVolume[1], vfLastVolume,
                           pfDeltaPitch, pfEnd, pfLoopLen);
            break;
        default:
            return 0;
        }
        if (m_fElGrande)
            AfterBigSampleMix();
        if (m_bOneShot) {
            if (dwSoFar >= dwLength)
                break;
            return 0; // reached the end of a one-shot sample
        }
        if (dwSoFar >= dwLength)
            break;
        // looped sample ran past the data, wrap and keep going
        dwStart += dwSoFar << dwInterleaved;
        dwLength -= dwSoFar;
        m_pfLastSample -= (m_pfLoopEnd - m_pfLoopStart);
        for (uint32_t i = 0; i < dwBufferCount; i++)
            ppBuffers[i] += dwStart;
    }
    m_pfLastPitch = pfNewPitch;
    m_cfLastK = cfK;
    m_cfLastB1 = cfB1;
    m_cfLastB2 = cfB2;
    return 1;
}

CVoice::CVoice()
{
    m_pControl = nullptr;
    m_pPitchBendIn = nullptr;
    m_pExpressionIn = nullptr;
    m_pVolumeIn = nullptr;
    m_pPanIn = nullptr;
    m_CCutOffFreqIn = nullptr;
    m_pSynth = nullptr;
    m_stMixTime = 0;
    m_stLastMix = 0;
    m_lDefaultPan = 0;
    m_prLastCutOff = 0;
    m_dwNoteID = 0;
    m_dwPriority = 0;
    m_nPart = 0;
    m_nKey = 0;
    m_fInUse = 0;
    m_fSustainOn = 0;
    m_fNoteOn = 0;
    m_fTag = 0;
    m_stStartTime = 0;
    m_stStopTime = 0x7fffffffffffffff;
    m_stWaveStopTime = 0;
    m_vrVolume = 0;
    m_fAllowOverlap = 0;
    m_dwGroup = 0;
    m_dwProgram = 0;
    m_dwVoiceId = 0;
    m_pRegion = nullptr;
    m_pReverbSend = nullptr;
    m_pChorusSend = nullptr;
    m_dwLoopType = 0;
    m_fIgnorePan = 0;
    for (int i = 0; i < MAX_DAUD_CHAN; i++) {
        m_vfLastVolume[i] = 0;
        m_vrLastVolume[i] = 0;
        m_vrBaseVolume[i] = 0;
    }
}

VREL CVoice::m_svrPanToVREL[128];

void CVoice::Init()
{
    static int fBeenHereBefore = 0;
    if (fBeenHereBefore)
        return;
    fBeenHereBefore = 1;
    CVoiceLFO::Init();
    CVoiceEG::Init();
    CDigitalAudio::Init();
    for (int nI = 1; nI < 128; nI++) {
        double flTemp = nI;
        flTemp /= 127.0;
        flTemp = log10(flTemp);
        flTemp *= 1000.0;
        m_svrPanToVREL[nI] = (int32_t)flTemp;
    }
    m_svrPanToVREL[0] = -2500;
}

void CVoice::StopVoice(STIME stTime)
{
    if (m_fNoteOn) {
        if (stTime <= m_stStartTime)
            stTime = m_stStartTime + 1;
        m_PitchEG.StopVoice(stTime);
        m_VolumeEG.StopVoice(stTime);
        m_fNoteOn = 0;
        m_fSustainOn = 0;
        m_stStopTime = stTime;
        m_stWaveStopTime = 0;
        if (m_dwLoopType == WLOOP_TYPE_RELEASE)
            m_DigitalAudio.BreakLoop();
    }
}

void CVoice::QuickStopVoice(STIME stTime)
{
    m_fTag = 1;
    if (m_fNoteOn || m_fSustainOn) {
        if (stTime <= m_stStartTime)
            stTime = m_stStartTime + 1;
        m_PitchEG.StopVoice(stTime);
        m_VolumeEG.QuickStopVoice(stTime, m_pSynth->m_dwSampleRate);
        m_fNoteOn = 0;
        m_fSustainOn = 0;
        m_stStopTime = stTime;
    } else {
        m_VolumeEG.QuickStopVoice(m_stStopTime, m_pSynth->m_dwSampleRate);
    }
}

int CVoice::StartVoice(CSynth* pSynth, CSourceRegion* pRegion, STIME stStartTime, CModWheelIn* pModWheelIn,
                       CPitchBendIn* pPitchBendIn, CExpressionIn* pExpressionIn, CVolumeIn* pVolumeIn,
                       CPanIn* pPanIn, CPressureIn* pPressureIn, CReverbIn* pReverbSend, CChorusIn* pChorusSend,
                       CCutOffFreqIn* pCCutOffFreqIn, CBusIds* pBusIds, uint16_t nKey, uint16_t nVelocity,
                       VREL vrVolume, PREL prPitch)
{
    m_pSynth = pSynth;
    CSourceArticulation* pArticulation = pRegion->m_pArticulation;
    if (pArticulation == nullptr)
        return 0;
    m_dwLoopType = pRegion->m_Sample.m_dwLoopType;
    if (!pSynth->m_fAllowVolumeChangeWhilePlayingNote)
        vrVolume += pVolumeIn->GetVolume(stStartTime);
    prPitch += pRegion->m_prTuning;
    m_dwGroup = pRegion->m_bGroup;
    m_fAllowOverlap = pRegion->m_bAllowOverlap;
    vrVolume += CMIDIRecorder::VelocityToVolume(nVelocity);
    vrVolume += pRegion->m_vrAttenuation;
    m_lDefaultPan = pRegion->m_pArticulation->m_sDefaultPan;
    m_fIgnorePan = pRegion->IsMultiChannel();
    if (pBusIds->m_dwBusCount == 1) {
        uint32_t dwFunctionID;
        if (m_pSynth->BusIDToFunctionID(pBusIds->m_dwBusIds[0], &dwFunctionID, nullptr, nullptr) &&
            dwFunctionID == DSBUSID_LEFT)
            m_fIgnorePan = 1;
    }
    VREL vrVolumeL;
    VREL vrVolumeR;
    if (pSynth->m_dwStereo && !pSynth->m_fAllowPanWhilePlayingNote && !m_fIgnorePan) {
        int32_t lPan = pPanIn->GetPan(stStartTime) + m_lDefaultPan;
        if (lPan < 0)
            lPan = 0;
        if (lPan > 127)
            lPan = 127;
        vrVolumeL = m_svrPanToVREL[127 - lPan] + vrVolume;
        vrVolumeR = m_svrPanToVREL[lPan] + vrVolume;
    } else {
        vrVolumeL = vrVolume;
        vrVolumeR = vrVolume;
    }
    VREL vrVolumeReverb = vrVolume;
    VREL vrVolumeChorus = vrVolume;
    PREL prBusPitchBend = 0;
    int fDynamic = 0;
    // MSGS mixes with bus ids {0, 1} -> {left, right}; the default reverb/chorus bus
    // ids of CBusIds don't resolve and keep whatever base volume they had.
    for (uint32_t i = 0; i < pBusIds->m_dwBusCount; i++) {
        uint32_t dwFunctionID;
        int32_t prGetPitch = 0;
        if (!m_pSynth->BusIDToFunctionID(pBusIds->m_dwBusIds[i], &dwFunctionID, &prGetPitch, nullptr))
            continue;
        if (!fDynamic)
            prBusPitchBend = prGetPitch;
        m_vrBaseVolume[i] = MIN_VOLUME;
        if (DSBUSID_IS_SPKR_LOC(dwFunctionID)) {
            if (pRegion->IsMultiChannel()) {
                if (pRegion->m_dwChannel & (1u << dwFunctionID))
                    m_vrBaseVolume[i] = vrVolume;
            } else if (dwFunctionID == DSBUSID_LEFT) {
                m_vrBaseVolume[i] = vrVolumeL;
            } else if (dwFunctionID == DSBUSID_RIGHT) {
                m_vrBaseVolume[i] = vrVolumeR;
            }
        } else {
            switch (dwFunctionID) {
            case DSBUSID_REVERB_SEND:
                m_vrBaseVolume[i] = vrVolumeReverb;
                break;
            case DSBUSID_CHORUS_SEND:
                m_vrBaseVolume[i] = vrVolumeChorus;
                break;
            case DSBUSID_NULL:
                m_vrBaseVolume[i] = MIN_VOLUME;
                break;
            case DSBUSID_DYNAMIC_0:
                fDynamic = 1;
                // fall through
            default:
                m_vrBaseVolume[i] = vrVolume;
            }
        }
        m_vrLastVolume[i] = MIN_VOLUME;
        m_vfLastVolume[i] = CDigitalAudio::VRELToVFRACT(MIN_VOLUME);
    }

    m_stMixTime = m_LFO.StartVoice(&pArticulation->m_LFO, stStartTime, pModWheelIn, pPressureIn);
    STIME stMixTime = m_LFO2.StartVoice(&pArticulation->m_LFO2, stStartTime, pModWheelIn, pPressureIn);
    if (stMixTime < m_stMixTime)
        m_stMixTime = stMixTime;
    stMixTime = m_PitchEG.StartVoice(&pArticulation->m_PitchEG, stStartTime, nKey, nVelocity, 0);
    if (stMixTime < m_stMixTime)
        m_stMixTime = stMixTime;
    // attack and release no shorter than a millisecond
    stMixTime = m_VolumeEG.StartVoice(&pArticulation->m_VolumeEG, stStartTime, nKey, nVelocity,
                                      pSynth->m_dwSampleRate / 1000);
    if (stMixTime < m_stMixTime)
        m_stMixTime = stMixTime;
    if (m_stMixTime > pSynth->m_stMaxSpan)
        m_stMixTime = pSynth->m_stMaxSpan;
    m_Filter = pArticulation->m_Filter;

    if (pRegion->m_Sample.m_pWave == nullptr || pRegion->m_Sample.m_pWave->m_pnWave == nullptr)
        return 0;
    m_DigitalAudio.StartVoice(pSynth, &pRegion->m_Sample, prPitch, (int32_t)nKey);
    m_pPitchBendIn = pPitchBendIn;
    m_pExpressionIn = pExpressionIn;
    m_pPanIn = pPanIn;
    m_pReverbSend = pReverbSend;
    m_pChorusSend = pChorusSend;
    m_CCutOffFreqIn = pCCutOffFreqIn;
    m_pVolumeIn = pVolumeIn;
    m_BusIds = *pBusIds;
    m_fNoteOn = 1;
    m_fTag = 0;
    m_fSustainOn = 0;
    m_stStartTime = stStartTime;
    m_stLastMix = stStartTime - 1;
    m_stStopTime = 0x7fffffffffffffff;
    m_stWaveStopTime = 0;

    if (m_stMixTime == 0) {
        // zero length attack, don't miss the initial pitch
        PREL prNewPitch;
        COEFF cfK, cfB1, cfB2;
        GetNewPitch(stStartTime, prNewPitch);
        m_prLastCutOff = (PREL)(m_CCutOffFreqIn->GetFrequency(stStartTime) - 64) * 100;
        GetNewCoeff(stStartTime, m_prLastCutOff, cfK, cfB1, cfB2);
        m_DigitalAudio.Mix(nullptr, 0, 0, 0, 0, nullptr, nullptr, prNewPitch + prBusPitchBend,
                           m_Filter.m_prCutoff != 0x7FFF, cfK, cfB1, cfB2);
    }
    m_vrVolume = MAX_VOLUME;
    return 1;
}

void CVoice::ClearVoice()
{
    m_fInUse = 0;
    m_DigitalAudio.ClearVoice();
}

void CVoice::GetNewVolume(STIME stTime, VREL& vrVolume, VREL& vrVolumeL, VREL& vrVolumeR, VREL& vrVolumeReverb,
                          VREL& vrVolumeChorus)
{
    STIME stMixTime = m_stMixTime;
    // the envelope volume also feeds voice stealing and the end-of-release check
    m_vrVolume = m_VolumeEG.GetVolume(stTime, &stMixTime);
    if (stMixTime < m_stMixTime)
        m_stMixTime = stMixTime;
    vrVolume = m_vrVolume;
    vrVolume += m_LFO.GetVolume(stTime, &stMixTime);
    if (stMixTime < m_stMixTime)
        m_stMixTime = stMixTime;
    vrVolume += m_pExpressionIn->GetVolume(stTime);
    if (m_pSynth->m_fAllowVolumeChangeWhilePlayingNote)
        vrVolume += m_pVolumeIn->GetVolume(stTime);
    vrVolume += m_pSynth->m_vrGainAdjust;
    vrVolumeL = vrVolume;
    vrVolumeR = vrVolume;
    if (m_pSynth->m_dwStereo && m_pSynth->m_fAllowPanWhilePlayingNote && !m_fIgnorePan) {
        int32_t lPan;
        if (m_pPanIn)
            lPan = m_pPanIn->GetPan(stTime) + m_lDefaultPan;
        else
            lPan = 63;
        if (lPan < 0)
            lPan = 0;
        if (lPan > 127)
            lPan = 127;
        vrVolumeL += m_svrPanToVREL[127 - lPan];
        vrVolumeR += m_svrPanToVREL[lPan];
    }
    vrVolumeReverb = vrVolume + m_pReverbSend->GetVolume(stTime);
    vrVolumeChorus = vrVolume + m_pChorusSend->GetVolume(stTime);
}

void CVoice::GetNewPitch(STIME stTime, PREL& prPitch)
{
    STIME stMixTime = m_stMixTime;
    prPitch = m_LFO.GetPitch(stTime, &stMixTime);
    if (m_stMixTime > stMixTime)
        m_stMixTime = stMixTime;
    prPitch += m_LFO2.GetPitch(stTime, &stMixTime);
    if (m_stMixTime > stMixTime)
        m_stMixTime = stMixTime;
    prPitch += m_PitchEG.GetPitch(stTime, &stMixTime);
    if (m_stMixTime > stMixTime)
        m_stMixTime = stMixTime;
    prPitch += m_pPitchBendIn->GetPitch(stTime);
}

// CVoiceFilter::GetCoeff with the cutoff at 0x7FFF (filter off). wdmaud's
// CSourceArticulation::Download never sets a cutoff, so this is the only branch MSGS
// can take; the coefficient tables are left out.
void CVoice::GetNewCoeff(STIME stTime, PREL prCutOff, COEFF& cfK, COEFF& cfB1, COEFF& cfB2)
{
    (void)stTime;
    (void)prCutOff;
    cfK = 0x40000000; // unity, 2.30 fixed point
    cfB1 = 0;
    cfB2 = 0;
}

uint32_t CVoice::Mix(int16_t** ppvBuffer, uint32_t dwBufferFlags, uint32_t dwLength, STIME stStart, STIME stEnd)
{
    int fInUse = 1;
    int fFullMix = 1;
    STIME stEndMix = stStart;
    STIME stStartMix = m_stStartTime;
    COEFF cfK, cfB1, cfB2;
    PREL prPitch;
    PREL prCutOff;
    VREL vrVolume, vrVolumeL, vrVolumeR;
    VREL vrVolumeReverb, vrVolumeChorus;
    VREL vrMaxVolumeDelta;
    VFRACT vfNewVolume[MAX_DAUD_CHAN];
    VFRACT vfLastVolume[MAX_DAUD_CHAN];
    int16_t* ppsMixBuffers[MAX_DAUD_CHAN];

    if (stStartMix < stStart)
        stStartMix = stStart;
    // wdmaud also bails out on a negative end time
    if (m_stLastMix >= stEnd || stEnd < 0)
        return 0;
    if (m_stLastMix >= stStartMix)
        stStartMix = m_stLastMix;

    while (stStartMix < stEnd && fInUse) {
        stEndMix = stStartMix + m_stMixTime;
        if (stEndMix > stEnd)
            stEndMix = stEnd;
        m_stMixTime = m_pSynth->m_stMaxSpan;
        if ((m_stLastMix < m_stStopTime) && (m_stStopTime < stEnd)) {
            if (m_stMixTime > (m_stStopTime - m_stLastMix))
                m_stMixTime = m_stStopTime - m_stLastMix;
        }
        GetNewPitch(stEndMix, prPitch);
        GetNewVolume(stEndMix, vrVolume, vrVolumeL, vrVolumeR, vrVolumeReverb, vrVolumeChorus);
        prCutOff = (PREL)(m_CCutOffFreqIn->GetFrequency(stEndMix) - 64) * 100;
        GetNewCoeff(stEndMix, prCutOff, cfK, cfB1, cfB2);
        if (m_VolumeEG.InRelease(stEndMix) && m_vrVolume < PERCEIVED_MIN_VOLUME) {
            // end of the release slope. break the loop so the mixer can't add a few
            // more looped samples (pop at the end).
            m_DigitalAudio.BreakLoop();
            fInUse = 0;
        }

        vrMaxVolumeDelta = 0;
        vfNewVolume[0] = 0;
        ppsMixBuffers[0] = nullptr;
        uint32_t dwMixBufferCount = 0;
        PREL prBusPitchBend = 0;
        int fDynamic = 0;
        if (dwBufferFlags & BUFFERFLAG_MULTIBUFFER) {
            for (uint32_t nBusID = 0; nBusID < m_BusIds.m_dwBusCount; nBusID++) {
                uint32_t dwFunctionalID;
                uint32_t dwBusIndex;
                int32_t prGetPitch;
                if (!m_pSynth->BusIDToFunctionID(m_BusIds.m_dwBusIds[nBusID], &dwFunctionalID, &prGetPitch,
                                                 &dwBusIndex))
                    continue;
                if (!fDynamic)
                    prBusPitchBend = prGetPitch;
                if (dwFunctionalID == DSBUSID_NULL)
                    continue;
                VREL vrTemp = vrVolume;
                if (dwFunctionalID == DSBUSID_LEFT)
                    vrTemp = vrVolumeL;
                if (dwFunctionalID == DSBUSID_RIGHT)
                    vrTemp = vrVolumeR;
                else if (dwFunctionalID == DSBUSID_REVERB_SEND)
                    vrTemp = vrVolumeReverb;
                else if (dwFunctionalID == DSBUSID_CHORUS_SEND)
                    vrTemp = vrVolumeChorus;
                else if (dwFunctionalID == DSBUSID_DYNAMIC_0)
                    fDynamic = 1;
                int32_t lDelta = abs(vrTemp - m_vrLastVolume[nBusID]);
                if (vrMaxVolumeDelta <= lDelta)
                    vrMaxVolumeDelta = lDelta;
                m_vrLastVolume[nBusID] = vrTemp;
                vrTemp += m_vrBaseVolume[nBusID];
                vfNewVolume[dwMixBufferCount] = CDigitalAudio::VRELToVFRACT(vrTemp);
                vfLastVolume[dwMixBufferCount] = m_vfLastVolume[nBusID];
                m_vfLastVolume[nBusID] = vfNewVolume[dwMixBufferCount];
                ppsMixBuffers[dwMixBufferCount] = &ppvBuffer[dwBusIndex][(stStartMix - stStart)];
                dwMixBufferCount++;
            }
        } else {
            // DX7 path, the one MSGS uses: one interleaved stereo buffer
            int32_t lDelta = abs(vrVolumeL - m_vrLastVolume[0]);
            if (lDelta >= 0)
                vrMaxVolumeDelta = lDelta;
            m_vrLastVolume[0] = vrVolumeL;
            vfNewVolume[0] = CDigitalAudio::VRELToVFRACT(m_vrBaseVolume[0] + vrVolumeL);
            vfLastVolume[0] = m_vfLastVolume[0];
            m_vfLastVolume[0] = vfNewVolume[0];
            dwMixBufferCount = 1;
            if (dwBufferFlags & BUFFERFLAG_INTERLEAVED) {
                lDelta = abs(vrVolumeR - m_vrLastVolume[1]);
                if (vrMaxVolumeDelta <= lDelta)
                    vrMaxVolumeDelta = lDelta;
                m_vrLastVolume[1] = vrVolumeR;
                vfNewVolume[1] = CDigitalAudio::VRELToVFRACT(m_vrBaseVolume[1] + vrVolumeR);
                vfLastVolume[1] = m_vfLastVolume[1];
                m_vfLastVolume[1] = vfNewVolume[1];
                ppsMixBuffers[0] = &ppvBuffer[0][(stStartMix - stStart) << 1];
            } else {
                ppsMixBuffers[0] = &ppvBuffer[0][(stStartMix - stStart)];
            }
        }
        if (dwMixBufferCount) {
            uint32_t dwIsFiltered = m_Filter.m_prCutoff != 0x7FFF;
            if (dwIsFiltered) {
                int32_t lDelta = abs(prCutOff - m_prLastCutOff);
                if (vrMaxVolumeDelta <= lDelta)
                    vrMaxVolumeDelta = lDelta;
                m_prLastCutOff = prCutOff;
            }
            fFullMix = m_DigitalAudio.Mix(ppsMixBuffers, dwMixBufferCount, (dwBufferFlags & BUFFERFLAG_INTERLEAVED),
                                          (uint32_t)(stEndMix - stStartMix), vrMaxVolumeDelta, vfNewVolume,
                                          vfLastVolume, prPitch + prBusPitchBend, dwIsFiltered, cfK, cfB1, cfB2);
            stStartMix = stEndMix;
        } else {
            fInUse = 0;
        }
    }
    m_fInUse = fInUse && fFullMix;
    if (!m_fInUse) {
        ClearVoice();
        m_stStopTime = stEndMix; // for the stats
    }
    m_stLastMix = stEndMix;
    return dwLength;
}
