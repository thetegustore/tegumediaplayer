#include "msgs.h"

#include <string.h>

int32_t MsgsDevice::Open(const CDLSCollection& dls, const MsgsCompatibility& compatibility)
{
    m_Synth.m_Instruments.m_fDefaultArticulation = compatibility.DefaultArticulation;
    m_Synth.m_Instruments.m_fAnyDrumKit = compatibility.AnyDrumKit;

    // CUserModeSynth::Open(NULL): 2 channel groups, 32 voices, no reverb, then
    // CSynth::Activate(22050, interleaved stereo)
    int32_t hr = m_Synth.Open(2, 32, 0);
    if (hr < 0)
        return hr;
    m_Synth.Activate(SampleRate, BUFFERFLAG_INTERLEAVED);
    hr = dls.Download(&m_Synth.m_Instruments, m_WaveBuffers);
    if (hr < 0)
        return hr;
    // CUserModeSynth::Activate(TRUE)
    m_Synth.Activate(SampleRate, BUFFERFLAG_INTERLEAVED);
    return 0;
}

STIME MsgsDevice::StampFor(uint64_t ullRenderedFrames)
{
    // GetCursors: frames -> 100 ns units, rounded
    int64_t rt = (int64_t)((double)ullRenderedFrames * 10000000.0 / (double)SampleRate + 0.5);
    rt += 10000 * (int64_t)LatencyMs;
    // CDSLink::RefTimeToSample truncates, so the round trip can land a frame early
    return rt * SampleRate / 10000000;
}

void MsgsDevice::ShortMsg(uint32_t dwMsg, STIME stTime)
{
    uint8_t bytes[4];
    memcpy(bytes, &dwMsg, 4);
    m_Synth.PlayBuffer(stTime, bytes, 4, 1);
}

void MsgsDevice::LongMsg(const uint8_t* pData, uint32_t cbData, STIME stTime)
{
    if (cbData == 0)
        return;
    m_Synth.PlayBuffer(stTime, pData, cbData, 1);
}

void MsgsDevice::Render(int16_t* pBuffer, uint32_t dwFrames)
{
    memset(pBuffer, 0, (size_t)dwFrames * 4);
    // CUserModeSynth::Render: bus ids {0,1} -> left/right, no bus pitch offsets,
    // buffer count m_dwStereo + 1, interleaved
    uint32_t dwIDs[2] = {0, 1};
    uint32_t dwFuncIDs[2] = {DSBUSID_LEFT, DSBUSID_RIGHT};
    int32_t lPitchBends[2] = {0, 0};
    int16_t* ppBuffers[2] = {pBuffer, nullptr};
    m_Synth.Mix(ppBuffers, dwIDs, dwFuncIDs, lPitchBends, 2, BUFFERFLAG_INTERLEAVED, dwFrames, m_llPosition);
    m_llPosition += dwFrames;
    m_ullRendered += dwFrames;
}
