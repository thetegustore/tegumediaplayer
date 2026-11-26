// wdmaud's own DLS reader (CDLSCollection/CDLSInstrument/CDLSRegion/CDLSWave) and the
// DirectMusic download buffers it builds for the synth.

#ifndef MSGS_DLS_H
#define MSGS_DLS_H

#include <stdint.h>

#include <memory>
#include <vector>

#include <windows.h>

#include <mmsystem.h>

#include <dls1.h>

class CInstManager;

struct DLSArticulation {
    std::vector<CONNECTION> Connections; // art1 and art2 chunks appended in file order
};

struct DLSWaveSample {
    WSMPL Header; // zeroed when the chunk is missing
    std::vector<WLOOP> Loops;
};

struct DLSRegion {
    DLSArticulation Art;
    DLSWaveSample Sample;
    RGNHEADER Header; // only the first 12 bytes of rgnh are read
    WAVELINK Link;
};

struct DLSInstrument {
    DLSArticulation Art;
    uint32_t cRegions = 0;
    uint32_t dwPatch = 0;
    std::vector<DLSRegion> Regions;
};

struct DLSWave {
    DLSWaveSample Sample;
    PCMWAVEFORMAT Format;
    // the DMUS_DOWNLOADINFO wave buffer. the synth plays out of a copy of it, see
    // CDLSCollection::Download.
    std::vector<uint8_t> Download;
};

class CDLSCollection {
public:
    // the bytes of a DLS file. returns an HRESULT. wdmaud fails the whole GS synth
    // open on any error here.
    int32_t Load(const std::vector<uint8_t>& file);

    // downloads every wave and instrument into the synth. the synth plays straight out
    // of the wave buffers and converts 8-bit ones in place, so each synth gets copies
    // in waveBuffers, which have to outlive it. that leaves one loaded collection
    // free to fill any number of synths.
    int32_t Download(CInstManager* pInstruments, std::vector<std::vector<uint8_t>>& waveBuffers) const;

private:
    uint32_t m_dwFirstWaveOffset = 0;
    std::vector<POOLCUE> m_Cues;
    std::vector<DLSWave*> m_Waves; // indexed by pool table cue
    std::vector<std::unique_ptr<DLSWave>> m_WaveStorage;
    std::vector<DLSInstrument> m_Instruments; // sized by colh, filled in file order
    uint32_t m_dwInstrumentsLoaded = 0;
    uint32_t m_dwDLId = 0; // CDLSCollection::sdwDLId: wave download ids in file order
};

#endif
