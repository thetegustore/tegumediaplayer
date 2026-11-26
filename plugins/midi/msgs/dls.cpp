// DLS collection loader, following wdmaud.drv CDLSCollection::RIFFLoad 18001ecf0,
// CDLSInstrument::RIFFLoad 180021d68, CDLSRegion::RIFFLoad 1800223c8,
// CDLSWave::RIFFLoad 18002292c, PostLoadProcessing 180021c58/180021cdc and the download
// builders CDLSWave::Loaddata 180021a78 / CDLSInstrument::Download 180020d84.
//
// chunk handling matches wdmaud: unknown chunks are skipped, rgn2 regions are ignored,
// art1 and art2 lists are read the same way, cue offsets are matched against the
// position of the first wave in the pool.

#include "dls.h"

#include <string.h>

#include <dmdls.h>

#include "synth.h"

#define DLS_E_INVALIDFILE ((int32_t)0x81400001) // wdmaud's "bad DLS" result
#define E_READ_FAULT ((int32_t)0x8007001E)

static uint32_t Fourcc(const char* s)
{
    return (uint32_t)(uint8_t)s[0] | ((uint32_t)(uint8_t)s[1] << 8) | ((uint32_t)(uint8_t)s[2] << 16) |
           ((uint32_t)(uint8_t)s[3] << 24);
}

// CRIFFChunk: id, size, data position (just past the 8-byte header) and list type
struct RiffChunk {
    uint32_t Id;
    uint32_t Size;
    uint32_t Pos;
    uint32_t Type;
};

class RiffCursor {
public:
    explicit RiffCursor(const std::vector<uint8_t>& file) : m_File(file), m_Pos(0) {}

    int32_t Read(void* pv, uint32_t cb)
    {
        if ((uint64_t)m_Pos + cb > m_File.size())
            return E_READ_FAULT;
        memcpy(pv, &m_File[m_Pos], cb);
        m_Pos += cb;
        return 0;
    }
    void Seek(uint32_t pos) { m_Pos = pos; }
    uint32_t Pos() const { return m_Pos; }

    // read a chunk header at the current position (CRIFFFile::Descend)
    int32_t Descend(RiffChunk& ck)
    {
        int32_t hr = Read(&ck.Id, 4);
        if (hr >= 0)
            hr = Read(&ck.Size, 4);
        if (hr < 0)
            return hr;
        ck.Pos = m_Pos;
        ck.Type = 0;
        if (ck.Id == Fourcc("RIFF") || ck.Id == Fourcc("LIST"))
            hr = Read(&ck.Type, 4);
        return hr;
    }

    // step past a child; returns 1 when the parent has no more children
    int32_t Next(const RiffChunk& parent, RiffChunk& ck)
    {
        Seek(ck.Pos + ck.Size + (ck.Size & 1));
        if ((uint64_t)m_Pos >= (uint64_t)parent.Pos + parent.Size)
            return 1;
        return Descend(ck);
    }

    // first child of a LIST
    int32_t First(const RiffChunk& parent, RiffChunk& ck)
    {
        Seek(parent.Pos + 4);
        if ((uint64_t)m_Pos >= (uint64_t)parent.Pos + parent.Size)
            return 1;
        return Descend(ck);
    }

private:
    const std::vector<uint8_t>& m_File;
    uint32_t m_Pos;
};

// CDLSArticulationHandler::LoadART1or2
static int32_t LoadArt(RiffCursor& rf, const RiffChunk& ck, DLSArticulation& art)
{
    rf.Seek(ck.Pos);
    CONNECTIONLIST list;
    int32_t hr = rf.Read(&list, sizeof(list));
    if (hr < 0)
        return hr;
    if (list.cbSize > 8)
        rf.Seek(rf.Pos() + list.cbSize - 8);
    for (uint32_t i = 0; i < list.cConnections; i++) {
        CONNECTION c;
        hr = rf.Read(&c, sizeof(c));
        if (hr < 0)
            return hr;
        art.Connections.push_back(c);
    }
    return 0;
}

// walk a lart/lar2 LIST and load its art1/art2 chunks
static int32_t LoadArtList(RiffCursor& rf, const RiffChunk& list, DLSArticulation& art)
{
    uint32_t artId = list.Type == Fourcc("lart") ? Fourcc("art1") : Fourcc("art2");
    RiffChunk ck;
    int32_t hr = rf.First(list, ck);
    while (hr == 0) {
        if (ck.Id == artId) {
            hr = LoadArt(rf, ck, art);
            if (hr < 0)
                return hr;
        }
        hr = rf.Next(list, ck);
    }
    return hr < 0 ? hr : 0;
}

// CDLSWaveSample::LoadWSMP
static int32_t LoadWsmp(RiffCursor& rf, const RiffChunk& ck, DLSWaveSample& ws)
{
    rf.Seek(ck.Pos);
    int32_t hr = rf.Read(&ws.Header, sizeof(WSMPL));
    if (hr < 0)
        return hr;
    if (ws.Header.cbSize < sizeof(WSMPL))
        return DLS_E_INVALIDFILE;
    if (ws.Header.cbSize > sizeof(WSMPL))
        rf.Seek(rf.Pos() + ws.Header.cbSize - sizeof(WSMPL));
    ws.Loops.resize(ws.Header.cSampleLoops);
    for (uint32_t i = 0; i < ws.Header.cSampleLoops; i++) {
        hr = rf.Read(&ws.Loops[i], sizeof(WLOOP));
        if (hr < 0)
            return hr;
        if (ws.Loops[i].cbSize > sizeof(WLOOP))
            rf.Seek(rf.Pos() + ws.Loops[i].cbSize - sizeof(WLOOP));
    }
    return 0;
}

static int32_t LoadRegion(RiffCursor& rf, const RiffChunk& rgn, DLSRegion& r)
{
    memset(&r.Sample.Header, 0, sizeof(r.Sample.Header));
    memset(&r.Header, 0, sizeof(r.Header));
    memset(&r.Link, 0, sizeof(r.Link));
    RiffChunk ck;
    int32_t hr = rf.First(rgn, ck);
    while (hr == 0) {
        if (ck.Id == Fourcc("rgnh")) {
            rf.Seek(ck.Pos);
            hr = rf.Read(&r.Header, 12);
        } else if (ck.Id == Fourcc("wlnk")) {
            rf.Seek(ck.Pos);
            hr = rf.Read(&r.Link, 12);
        } else if (ck.Id == Fourcc("wsmp")) {
            hr = LoadWsmp(rf, ck, r.Sample);
        } else if (ck.Id == Fourcc("LIST") && (ck.Type == Fourcc("lart") || ck.Type == Fourcc("lar2"))) {
            hr = LoadArtList(rf, ck, r.Art);
        }
        if (hr < 0)
            return hr;
        hr = rf.Next(rgn, ck);
    }
    return hr < 0 ? hr : 0;
}

static int32_t LoadInstrument(RiffCursor& rf, const RiffChunk& ins, DLSInstrument& inst)
{
    RiffChunk ck;
    int32_t hr = rf.First(ins, ck);
    while (hr == 0) {
        if (ck.Id == Fourcc("insh")) {
            INSTHEADER insh;
            rf.Seek(ck.Pos);
            hr = rf.Read(&insh, sizeof(insh));
            if (hr < 0)
                return hr;
            inst.cRegions = insh.cRegions;
            // melodic bank msb/lsb to bits 16/8, drum flag kept in bit 31
            inst.dwPatch = (insh.Locale.ulBank & 0x80000000) | ((insh.Locale.ulBank & 0x7F7F) << 8) |
                           (insh.Locale.ulInstrument & 0x7F);
            inst.Regions.clear();
            inst.Regions.reserve(insh.cRegions);
        } else if (ck.Id == Fourcc("LIST") && (ck.Type == Fourcc("lart") || ck.Type == Fourcc("lar2"))) {
            hr = LoadArtList(rf, ck, inst.Art);
        } else if (ck.Id == Fourcc("LIST") && ck.Type == Fourcc("lrgn")) {
            RiffChunk rck;
            hr = rf.First(ck, rck);
            while (hr == 0) {
                if (rck.Id == Fourcc("LIST") && rck.Type == Fourcc("rgn ")) {
                    // CDLSInstrument::LoadRGN: more regions than insh promised is an error
                    if (inst.Regions.size() >= inst.cRegions)
                        return DLS_E_INVALIDFILE;
                    inst.Regions.emplace_back();
                    hr = LoadRegion(rf, rck, inst.Regions.back());
                    if (hr < 0)
                        return hr;
                }
                hr = rf.Next(ck, rck);
            }
            if (hr < 0)
                return hr;
            hr = 0;
        }
        if (hr < 0)
            return hr;
        hr = rf.Next(ins, ck);
    }
    return hr < 0 ? hr : 0;
}

static int32_t LoadWave(RiffCursor& rf, const RiffChunk& wave, DLSWave& w, uint32_t& dwDLId)
{
    memset(&w.Sample.Header, 0, sizeof(w.Sample.Header));
    memset(&w.Format, 0, sizeof(w.Format));
    RiffChunk ck;
    int32_t hr = rf.First(wave, ck);
    while (hr == 0) {
        if (ck.Id == Fourcc("wsmp")) {
            hr = LoadWsmp(rf, ck, w.Sample);
        } else if (ck.Id == Fourcc("fmt ")) {
            rf.Seek(ck.Pos);
            hr = rf.Read(&w.Format, 16);
            if (hr >= 0 && w.Format.wf.wFormatTag != WAVE_FORMAT_PCM)
                hr = DLS_E_INVALIDFILE;
        } else if (ck.Id == Fourcc("data")) {
            // CDLSWave::Loaddata: the download buffer is built here, with 4 spare bytes
            // past the data for the synth's extra interpolation sample
            uint32_t cbTotal = ck.Size + 64;
            w.Download.assign(cbTotal, 0);
            uint8_t* p = w.Download.data();
            DMUS_DOWNLOADINFO* pInfo = (DMUS_DOWNLOADINFO*)p;
            pInfo->dwDLType = DMUS_DOWNLOADINFO_WAVE;
            pInfo->dwDLId = dwDLId;
            pInfo->dwNumOffsetTableEntries = 2;
            pInfo->cbSize = cbTotal;
            ULONG* pOffsets = (ULONG*)(p + 16);
            pOffsets[0] = 24;
            pOffsets[1] = 56;
            DMUS_WAVE* pWave = (DMUS_WAVE*)(p + 24);
            pWave->ulWaveDataIdx = 1;
            memcpy(&pWave->WaveformatEx, &w.Format, 16);
            pWave->WaveformatEx.cbSize = 0;
            DMUS_WAVEDATA* pData = (DMUS_WAVEDATA*)(p + 56);
            pData->cbSize = ck.Size;
            rf.Seek(ck.Pos);
            hr = rf.Read(p + 60, ck.Size);
            if (hr >= 0)
                dwDLId++;
            else
                w.Download.clear();
        }
        if (hr < 0)
            return hr;
        hr = rf.Next(wave, ck);
    }
    return hr < 0 ? hr : 0;
}

int32_t CDLSCollection::Load(const std::vector<uint8_t>& file)
{
    if (file.size() > 0x7FFFFFFF)
        return DLS_E_INVALIDFILE;

    RiffCursor rf(file);
    RiffChunk root;
    int32_t hr = rf.Descend(root);
    if (hr < 0)
        return hr;
    if (root.Id != Fourcc("RIFF") || root.Type != Fourcc("DLS "))
        return (int32_t)0x80070057; // E_INVALIDARG

    RiffChunk ck;
    hr = rf.First(root, ck);
    while (hr == 0) {
        if (ck.Id == Fourcc("colh")) {
            uint32_t cInstruments;
            rf.Seek(ck.Pos);
            hr = rf.Read(&cInstruments, 4);
            if (hr < 0)
                return hr;
            m_Instruments.clear();
            m_Instruments.resize(cInstruments);
            m_dwInstrumentsLoaded = 0;
        } else if (ck.Id == Fourcc("ptbl")) {
            uint32_t hdr[2];
            rf.Seek(ck.Pos);
            hr = rf.Read(hdr, 8);
            if (hr < 0)
                return hr;
            if (hdr[0] > 8)
                rf.Seek(rf.Pos() + hdr[0] - 8);
            m_Cues.resize(hdr[1]);
            if (hdr[1]) {
                hr = rf.Read(m_Cues.data(), 4 * hdr[1]);
                if (hr < 0)
                    return hr;
            }
            m_Waves.assign(hdr[1], nullptr);
        } else if (ck.Id == Fourcc("LIST") && ck.Type == Fourcc("lins")) {
            RiffChunk ick;
            hr = rf.First(ck, ick);
            while (hr == 0) {
                if (ick.Id == Fourcc("LIST") && ick.Type == Fourcc("ins ")) {
                    // CDLSCollection::LoadINS
                    if (m_dwInstrumentsLoaded >= m_Instruments.size())
                        return DLS_E_INVALIDFILE;
                    hr = LoadInstrument(rf, ick, m_Instruments[m_dwInstrumentsLoaded]);
                    if (hr < 0)
                        return hr;
                    m_dwInstrumentsLoaded++;
                }
                hr = rf.Next(ck, ick);
            }
            if (hr < 0)
                return hr;
        } else if (ck.Id == Fourcc("LIST") && ck.Type == Fourcc("wvpl")) {
            RiffChunk wck;
            hr = rf.First(ck, wck);
            while (hr == 0) {
                if (wck.Id == Fourcc("LIST") && wck.Type == Fourcc("wave")) {
                    // CDLSCollection::Loadwave: the first wave seen is offset 0
                    if (m_dwFirstWaveOffset == 0)
                        m_dwFirstWaveOffset = wck.Pos;
                    std::unique_ptr<DLSWave> w(new DLSWave);
                    hr = LoadWave(rf, wck, *w, m_dwDLId);
                    if (hr < 0)
                        return hr;
                    size_t i = 0;
                    for (; i < m_Cues.size(); i++) {
                        if (wck.Pos - m_dwFirstWaveOffset == m_Cues[i].ulOffset)
                            break;
                    }
                    if (i == m_Cues.size())
                        return DLS_E_INVALIDFILE;
                    m_Waves[i] = w.get();
                    m_WaveStorage.push_back(std::move(w));
                }
                hr = rf.Next(ck, wck);
            }
            if (hr < 0)
                return hr;
        }
        if (hr < 0)
            return hr;
        hr = rf.Next(root, ck);
    }
    if (hr < 0)
        return hr;

    // PostLoadProcessing: every count promised by colh/insh has to be there and every
    // wave link has to hit the pool table
    if (m_Waves.empty() || m_Instruments.empty() || m_dwInstrumentsLoaded != m_Instruments.size())
        return DLS_E_INVALIDFILE;
    for (const DLSInstrument& inst : m_Instruments) {
        if (inst.cRegions == 0 || inst.Regions.size() != inst.cRegions)
            return DLS_E_INVALIDFILE;
        for (const DLSRegion& r : inst.Regions) {
            if (r.Link.ulTableIndex >= m_Waves.size())
                return DLS_E_INVALIDFILE;
        }
    }
    return 0;
}

// CDLSInstrument::Download: one DMUS_DOWNLOADINFO_INSTRUMENT2 buffer per instrument
static int32_t DownloadInstrument(const DLSInstrument& inst, CInstManager* pInstruments)
{
    uint32_t cRegions = inst.cRegions;
    uint32_t cbSize = 72 * cRegions + 40;
    uint32_t cEntries = cRegions + 1;
    uint32_t cGlobal = (uint32_t)inst.Art.Connections.size();
    if (cGlobal) {
        cEntries += 2;
        cbSize += 12 * cGlobal + 20;
    }
    for (const DLSRegion& r : inst.Regions) {
        if (!r.Art.Connections.empty()) {
            cEntries += 2;
            cbSize += 12 * (uint32_t)r.Art.Connections.size() + 20;
        }
    }
    cbSize += 4 * cEntries;

    std::vector<uint8_t> buf(cbSize, 0);
    uint8_t* base = buf.data();
    DMUS_DOWNLOADINFO* pInfo = (DMUS_DOWNLOADINFO*)base;
    pInfo->dwDLType = DMUS_DOWNLOADINFO_INSTRUMENT2;
    pInfo->dwDLId = 0;
    pInfo->dwNumOffsetTableEntries = cEntries;
    pInfo->cbSize = cbSize;
    ULONG* pOffsets = (ULONG*)(base + 16);
    uint8_t* p = base + 16 + 4 * cEntries;
    pOffsets[0] = (ULONG)(p - base);
    DMUS_INSTRUMENT* pInst = (DMUS_INSTRUMENT*)p;
    pInst->ulPatch = inst.dwPatch;
    pInst->ulFlags = DMUS_INSTRUMENT_GM_INSTRUMENT;
    p += sizeof(DMUS_INSTRUMENT);
    uint32_t idx = 1;
    if (cGlobal) {
        pInst->ulGlobalArtIdx = idx;
        pOffsets[idx++] = (ULONG)(p - base);
        DMUS_ARTICULATION2* pArt = (DMUS_ARTICULATION2*)p;
        pArt->ulArtIdx = idx;
        p += sizeof(DMUS_ARTICULATION2);
        pOffsets[idx++] = (ULONG)(p - base);
        CONNECTIONLIST* pList = (CONNECTIONLIST*)p;
        pList->cbSize = sizeof(CONNECTIONLIST);
        pList->cConnections = cGlobal;
        p += sizeof(CONNECTIONLIST);
        memcpy(p, inst.Art.Connections.data(), 12 * cGlobal);
        p += 12 * cGlobal;
    }
    DMUS_REGION* pPrev = nullptr;
    for (const DLSRegion& r : inst.Regions) {
        if (pPrev)
            pPrev->ulNextRegionIdx = idx;
        else
            pInst->ulFirstRegionIdx = idx;
        pOffsets[idx++] = (ULONG)(p - base);
        DMUS_REGION* pRgn = (DMUS_REGION*)p;
        p += sizeof(DMUS_REGION);
        pRgn->RangeKey = r.Header.RangeKey;
        pRgn->RangeVelocity = r.Header.RangeVelocity;
        pRgn->fusOptions = r.Header.fusOptions;
        pRgn->usKeyGroup = r.Header.usKeyGroup;
        pRgn->WaveLink = r.Link;
        pRgn->WSMP = r.Sample.Header;
        if (!r.Sample.Loops.empty())
            pRgn->WLOOP[0] = r.Sample.Loops[0];
        if (!r.Art.Connections.empty()) {
            uint32_t c = (uint32_t)r.Art.Connections.size();
            pRgn->ulRegionArtIdx = idx;
            pOffsets[idx++] = (ULONG)(p - base);
            DMUS_ARTICULATION2* pArt = (DMUS_ARTICULATION2*)p;
            pArt->ulArtIdx = idx;
            p += sizeof(DMUS_ARTICULATION2);
            pOffsets[idx++] = (ULONG)(p - base);
            CONNECTIONLIST* pList = (CONNECTIONLIST*)p;
            pList->cbSize = sizeof(CONNECTIONLIST);
            pList->cConnections = c;
            p += sizeof(CONNECTIONLIST);
            memcpy(p, r.Art.Connections.data(), 12 * c);
            p += 12 * c;
        }
        pPrev = pRgn;
    }
    void* hDownload = nullptr;
    int fFree = 0;
    int32_t hr = pInstruments->Download(&hDownload, base, &fFree);
    return hr < 0 ? hr : 0;
}

int32_t CDLSCollection::Download(CInstManager* pInstruments, std::vector<std::vector<uint8_t>>& waveBuffers) const
{
    waveBuffers.reserve(waveBuffers.size() + m_Waves.size());
    for (const DLSWave* w : m_Waves) {
        // wdmaud dereferences unmatched cues; treat a hole as a bad file instead
        if (w == nullptr || w->Download.empty())
            return DLS_E_INVALIDFILE;
        std::vector<uint8_t>& buffer = waveBuffers.emplace_back(w->Download);
        void* hDownload = nullptr;
        int fFree = 0;
        int32_t hr = pInstruments->Download(&hDownload, buffer.data(), &fFree);
        if (hr < 0)
            return hr;
    }
    for (const DLSInstrument& inst : m_Instruments) {
        int32_t hr = DownloadInstrument(inst, pInstruments);
        if (hr < 0)
            return hr;
    }
    return 0;
}
