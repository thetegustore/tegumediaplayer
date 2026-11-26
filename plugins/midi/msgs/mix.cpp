// interleaved stereo mix loops, from wdmaud.drv CDigitalAudio::Mix16 18002dd74 and
// Mix8 18002df1c. these are the C loops of dmsynth mix.cpp plus a saturating add into
// the output buffer (the C version wrapped, the x86 asm saturated; wdmaud x64 clamps).

#include "synth.h"

static inline int16_t SaturateAdd(int16_t sDst, int32_t lAdd)
{
    int32_t lSum = sDst + lAdd;
    if (lSum > 0x7FFF)
        lSum = 0x7FFF;
    if (lSum < -32768)
        lSum = -32768;
    return (int16_t)lSum;
}

uint32_t CDigitalAudio::Mix16(int16_t* pBuffer, uint32_t dwLength, uint32_t dwDeltaPeriod, VFRACT vfDeltaLVolume,
                              VFRACT vfDeltaRVolume, VFRACT vfLastVolume[], PFRACT pfDeltaPitch,
                              PFRACT pfSampleLength, PFRACT pfLoopLength)
{
    uint32_t dwI = 0;
    uint32_t dwIncDelta = dwDeltaPeriod;
    const int16_t* pcWave = m_pnWave;
    PFRACT pfSamplePos = m_pfLastSample;
    VFRACT vfLVolume = vfLastVolume[0];
    VFRACT vfRVolume = vfLastVolume[1];
    PFRACT pfPitch = m_pfLastPitch;
    PFRACT pfPFract = pfPitch << 8;
    VFRACT vfLVFract = vfLVolume << 8; // high resolution copies for the ramps
    VFRACT vfRVFract = vfRVolume << 8;
    dwLength <<= 1;

    while (dwI < dwLength) {
        if (pfSamplePos >= pfSampleLength) {
            if (pfLoopLength)
                pfSamplePos -= pfLoopLength;
            else
                break;
        }
        dwIncDelta--;
        if (!dwIncDelta) {
            dwIncDelta = dwDeltaPeriod;
            pfPFract += pfDeltaPitch;
            pfPitch = pfPFract >> 8;
            vfLVFract += vfDeltaLVolume;
            vfLVolume = vfLVFract >> 8;
            vfRVFract += vfDeltaRVolume;
            vfRVolume = vfRVFract >> 8;
        }
        uint32_t dwPosition = (uint32_t)(pfSamplePos >> 12);
        int32_t dwFract = pfSamplePos & 0xFFF;
        pfSamplePos += pfPitch;

        int32_t lA = pcWave[dwPosition];
        int32_t lM = ((pcWave[dwPosition + 1] - lA) * dwFract) >> 12;
        lM += lA;
        // 12 bit volume, 16 bit sample, >> 13 keeps headroom for the final << 1
        int32_t lL = (vfLVolume * lM) >> 13;
        int32_t lR = (vfRVolume * lM) >> 13;
        pBuffer[dwI] = SaturateAdd(pBuffer[dwI], lL);
        pBuffer[dwI + 1] = SaturateAdd(pBuffer[dwI + 1], lR);
        dwI += 2;
    }
    vfLastVolume[0] = vfLVolume;
    vfLastVolume[1] = vfRVolume;
    m_pfLastPitch = pfPitch;
    m_pfLastSample = pfSamplePos;
    return dwI >> 1;
}

uint32_t CDigitalAudio::Mix8(int16_t* pBuffer, uint32_t dwLength, uint32_t dwDeltaPeriod, VFRACT vfDeltaLVolume,
                             VFRACT vfDeltaRVolume, VFRACT vfLastVolume[], PFRACT pfDeltaPitch,
                             PFRACT pfSampleLength, PFRACT pfLoopLength)
{
    uint32_t dwI = 0;
    uint32_t dwIncDelta = dwDeltaPeriod;
    const signed char* pcWave = (const signed char*)m_pnWave;
    PFRACT pfSamplePos = m_pfLastSample;
    VFRACT vfLVolume = vfLastVolume[0];
    VFRACT vfRVolume = vfLastVolume[1];
    PFRACT pfPitch = m_pfLastPitch;
    PFRACT pfPFract = pfPitch << 8;
    VFRACT vfLVFract = vfLVolume << 8;
    VFRACT vfRVFract = vfRVolume << 8;
    dwLength <<= 1;

    while (dwI < dwLength) {
        if (pfSamplePos >= pfSampleLength) {
            if (pfLoopLength)
                pfSamplePos -= pfLoopLength;
            else
                break;
        }
        dwIncDelta--;
        if (!dwIncDelta) {
            dwIncDelta = dwDeltaPeriod;
            pfPFract += pfDeltaPitch;
            pfPitch = pfPFract >> 8;
            vfLVFract += vfDeltaLVolume;
            vfLVolume = vfLVFract >> 8;
            vfRVFract += vfDeltaRVolume;
            vfRVolume = vfRVFract >> 8;
        }
        uint32_t dwPosition = (uint32_t)(pfSamplePos >> 12);
        int32_t dwFract = pfSamplePos & 0xFFF;
        pfSamplePos += pfPitch;

        int32_t lLM = pcWave[dwPosition];
        int32_t lM = ((pcWave[dwPosition + 1] - lLM) * dwFract) >> 12;
        lM += lLM;
        int32_t lL = (vfLVolume * lM) >> 5;
        int32_t lR = (vfRVolume * lM) >> 5;
        pBuffer[dwI] = SaturateAdd(pBuffer[dwI], lL);
        pBuffer[dwI + 1] = SaturateAdd(pBuffer[dwI + 1], lR);
        dwI += 2;
    }
    vfLastVolume[0] = vfLVolume;
    vfLastVolume[1] = vfRVolume;
    m_pfLastPitch = pfPitch;
    m_pfLastSample = pfSamplePos;
    return dwI >> 1;
}
