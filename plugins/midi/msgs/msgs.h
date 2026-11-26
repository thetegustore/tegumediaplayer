// the "Microsoft GS Wavetable Synth" midiOut device as wdmaud sets it up
// (CMicrosoftGSWavetableSynth + CUserModeSynth + CDSLink), minus WASAPI.

#ifndef MSGS_MSGS_H
#define MSGS_MSGS_H

#include "dls.h"
#include "synth.h"

// behaviors the player adds to the synth for sound sets the GS synth can't play in full,
// see CInstManager. all off is the GS synth as it is.
struct MsgsCompatibility {
    bool DefaultArticulation = false;
    bool AnyDrumKit = false;
};

class MsgsDevice {
public:
    static const uint32_t SampleRate = 22050; // CUserModeSynth default, Open(NULL) keeps it
    static const uint32_t LatencyMs = 200;    // CMicrosoftGSWavetableSynth default latency
    // CWasapiRenderer primes half of its 200 ms buffer with silence, so the render
    // position starts this many frames ahead of the "rendered" cursor
    static const uint32_t PrimeFrames = SampleRate * LatencyMs / 1000 / 2;

    // CMicrosoftGSWavetableSynth::LoadDLSFile with the collection already loaded.
    // returns an HRESULT.
    int32_t Open(const CDLSCollection& dls, const MsgsCompatibility& compatibility);

    // the timestamp GetTimeNow would give a message sent when dwRenderedFrames had
    // been rendered: rendered time + 200 ms latency, through the reference time
    // round trip CWasapiRenderer::GetCursors / CDSLink::RefTimeToSample do
    static STIME StampFor(uint64_t ullRenderedFrames);
    STIME TimeNow() const { return StampFor(m_ullRendered); }

    // SendMIDIEvent / SendMIDILongEvent with an explicit stamp, channel group 1
    void ShortMsg(uint32_t dwMsg, STIME stTime);
    void LongMsg(const uint8_t* pData, uint32_t cbData, STIME stTime);

    // one CDSLink::SynthProc pass: CUserModeSynth::Render into an interleaved stereo
    // 16-bit buffer of dwFrames frames
    void Render(int16_t* pBuffer, uint32_t dwFrames);

    uint64_t Rendered() const { return m_ullRendered; }
    int64_t Position() const { return m_llPosition; }
    bool IsIdle() const { return m_Synth.IsIdle(); }

private:
    // the synth's copies of the wave buffers, declared first so they outlive the synth
    // (waves point into them)
    std::vector<std::vector<uint8_t>> m_WaveBuffers;
    CSynth m_Synth;
    uint64_t m_ullRendered = 0;           // CWasapiRenderer cursor used by GetTimeNow
    int64_t m_llPosition = PrimeFrames;   // cursor CDSLink passes to Render
};

#endif
