// Microsoft GS Wavetable Synth engine, recovered from wdmaud.drv 10.0.19041.4355 (x64).
//
// wdmaud.drv statically links the DirectMusic software synth (CSynth/CControlLogic/
// CVoice/CDigitalAudio). The class and member names follow the wdmaud public symbols
// and the Win2K3 dmsynth source the code was built from; the behavior follows the
// wdmaud binary wherever the two differ. Differences that matter are commented at the
// spot. Pieces that MSGS can never reach (DX8 wave streaming, DLS2 filters, MMX and
// multi-buffer mixers, reverb, perf stats, locking) are left out; see the notes at
// each omission.

#ifndef MSGS_SYNTH_H
#define MSGS_SYNTH_H

#include <stdint.h>

#include "clist.h"

typedef int32_t PREL;    // pitch cents
typedef int16_t PRELS;
typedef int32_t VREL;    // volume cents (1/100 dB)
typedef int16_t VRELS;
typedef int16_t TRELS;
typedef int64_t STIME;   // time in samples
typedef int32_t PFRACT;  // pitch increment, 20.12 fixed point
typedef int32_t VFRACT;  // volume, 12 bit fraction
typedef uint32_t COEFF;
typedef int16_t SPERCENT;

#define MIDI_NOTEOFF 0x80
#define MIDI_NOTEON 0x90
#define MIDI_CCHANGE 0xB0
#define MIDI_PCHANGE 0xC0
#define MIDI_MTOUCH 0xD0
#define MIDI_PBEND 0xE0

#define CC_BANKSELECTH 0x00
#define CC_BANKSELECTL 0x20
#define CC_MODWHEEL 0x01
#define CC_VOLUME 0x07
#define CC_PAN 0x0A
#define CC_EXPRESSION 0x0B
#define CC_SUSTAIN 0x40
#define CC_CUTOFFFREQ 0x4A
#define CC_REVERB 0x5B
#define CC_CHORUS 0x5D
#define CC_ALLSOUNDSOFF 0x78
#define CC_RESETALL 0x79
#define CC_ALLNOTESOFF 0x7B
#define CC_MONOMODE 0x7E
#define CC_POLYMODE 0x7F
#define CC_DATAENTRYMSB 0x06
#define CC_DATAENTRYLSB 0x26
#define CC_NRPN_LSB 0x62
#define CC_NRPN_MSB 0x63
#define CC_RPN_LSB 0x64
#define CC_RPN_MSB 0x65

#define RPN_PITCHBEND 0x00
#define RPN_FINETUNE 0x01
#define RPN_COARSETUNE 0x02

#define SFORMAT_16 1
#define SFORMAT_8 2
#define SPLAY_MMX 0x10
#define SPLAY_INTERLEAVED 0x40
#define SPLAY_FILTERED 0x80

#define BUFFERFLAG_MONO 0x00000000
#define BUFFERFLAG_INTERLEAVED 0x00000001
#define BUFFERFLAG_MULTIBUFFER 0x00000002

#define MAX_VOLUME 0
#define MIN_VOLUME -9600
#define PERCEIVED_MIN_VOLUME -8000
#define MAX_DAUD_CHAN 32

#define MAXDB 0
#define MINDB -100

// dsound/dls/dmdls values, guarded because some files also pull in the SDK headers
#ifndef DSBUSID_LEFT
#define DSBUSID_LEFT 0
#define DSBUSID_RIGHT 1
#define DSBUSID_REVERB_SEND 64
#define DSBUSID_CHORUS_SEND 65
#define DSBUSID_DYNAMIC_0 512
#define DSBUSID_NULL 0xFFFFFFFF
#endif
#ifndef DSBUSID_IS_SPKR_LOC
#define DSBUSID_IS_SPKR_LOC(id) ((id) <= 17)
#endif

#define F_INSTRUMENT_DRUMS 0x80000000
#ifndef WLOOP_TYPE_FORWARD
#define WLOOP_TYPE_FORWARD 0
#endif
#ifndef WLOOP_TYPE_RELEASE
#define WLOOP_TYPE_RELEASE 1
#endif
#ifndef F_WAVELINK_MULTICHANNEL
#define F_WAVELINK_MULTICHANNEL 0x0002
#endif
#ifndef WAVELINK_CHANNEL_LEFT
#define WAVELINK_CHANNEL_LEFT 0x0001
#endif
#ifndef F_RGN_OPTION_SELFNONEXCLUSIVE
#define F_RGN_OPTION_SELFNONEXCLUSIVE 0x0001
#endif
#ifndef DMUS_INSTRUMENT_GM_INSTRUMENT
#define DMUS_INSTRUMENT_GM_INSTRUMENT 1
#endif

#define FORCEBOUNDS(data, min, max) \
    {                               \
        if (data < min)             \
            data = min;             \
        else if (data > max)        \
            data = max;             \
    }

class CControlLogic;
class CSynth;

class CBusIds {
public:
    CBusIds();
    uint32_t m_dwBusCount;
    uint32_t m_dwBusIds[MAX_DAUD_CHAN];
};

class CSourceLFO {
public:
    CSourceLFO();
    void Init(uint32_t dwSampleRate);
    void SetSampleRate(int32_t lChange);
    void Verify();
    PFRACT m_pfFrequency;
    STIME m_stDelay;
    VRELS m_vrMWVolumeScale;
    PRELS m_prMWPitchScale;
    VRELS m_vrVolumeScale;
    PRELS m_prPitchScale;
    PRELS m_prCPPitchScale;
    VRELS m_vrCPVolumeScale;
    PRELS m_prCutoffScale;
    PRELS m_prMWCutoffScale;
    PRELS m_prCPCutoffScale;
};

class CSourceEG {
public:
    CSourceEG();
    void SetSampleRate(int32_t lChange);
    void Init();
    void Verify();
    STIME m_stAttack;
    STIME m_stDecay;
    STIME m_stRelease;
    TRELS m_trVelAttackScale;
    TRELS m_trKeyDecayScale;
    SPERCENT m_pcSustain;
    int16_t m_sScale;
    STIME m_stDelay;
    STIME m_stHold;
    TRELS m_trKeyHoldScale;
    PRELS m_prCutoffScale;
};

class CSourceFilter {
public:
    CSourceFilter();
    void SetSampleRate(int32_t lChange);
    void Init(uint32_t dwSampleRate);
    void Verify();
    PRELS m_prSampleRate;
    PRELS m_prCutoff;
    PRELS m_prCutoffSRAdjust;
    VRELS m_vrQ;
    uint32_t m_iQIndex;
    PRELS m_prVelScale;
    PRELS m_prKeyScale;
};

struct _DMUS_DOWNLOADINFO;

class CSourceArticulation {
public:
    CSourceArticulation();
    int32_t Download(_DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], uint32_t dwIndex, uint32_t dwSampleRate,
                     int fNewFormat);
    void Init(uint32_t dwSampleRate);
    void Verify();
    void AddRef();
    void Release();
    void SetSampleRate(uint32_t dwSampleRate);
    CSourceEG m_PitchEG;
    CSourceEG m_VolumeEG;
    CSourceLFO m_LFO;
    uint32_t m_dwSampleRate;
    uint16_t m_wUsageCount;
    int16_t m_sDefaultPan;
    CSourceLFO m_LFO2;
    CSourceFilter m_Filter;
};

class CWave : public CListItem {
public:
    CWave();
    ~CWave();
    void Release();
    void AddRef();
    void PlayOn();
    void PlayOff();
    CWave* GetNext() { return (CWave*)CListItem::GetNext(); }
    uint32_t m_dwSampleLength;
    uint32_t m_dwSampleRate;
    int16_t* m_pnWave; // points into the download buffer, which the DLS collection owns
    uint32_t m_dwID;
    uint16_t m_wUsageCount;
    uint16_t m_wPlayCount;
    uint8_t m_bSampleType;
};

class CWavePool : public CList {
public:
    CWave* GetHead() { return (CWave*)CList::GetHead(); }
    CWave* RemoveHead() { return (CWave*)CList::RemoveHead(); }
};

class CSourceSample {
public:
    CSourceSample();
    ~CSourceSample();
    int CopyFromWave();
    void Verify();
    CWave* m_pWave;
    uint32_t m_dwLoopStart;
    uint32_t m_dwLoopEnd;
    uint32_t m_dwSampleLength;
    uint32_t m_dwSampleRate;
    PRELS m_prFineTune;
    uint32_t m_dwID;
    uint8_t m_bSampleType;
    uint8_t m_bOneShot;
    uint8_t m_bMIDIRootKey;
    uint32_t m_dwLoopType;
};

class CSourceRegion : public CListItem {
public:
    CSourceRegion();
    ~CSourceRegion();
    CSourceRegion* GetNext() { return (CSourceRegion*)CListItem::GetNext(); }
    void SetSampleRate(uint32_t dwSampleRate);
    int32_t Download(_DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], uint32_t* pdwRegionIX, uint32_t dwSampleRate,
                     int fNewFormat);
    CSourceSample m_Sample;
    CSourceArticulation* m_pArticulation;
    VRELS m_vrAttenuation;
    PRELS m_prTuning;
    uint8_t m_bAllowOverlap;
    uint8_t m_bKeyHigh;
    uint8_t m_bKeyLow;
    uint8_t m_bGroup;
    uint8_t m_bVelocityHigh;
    uint8_t m_bVelocityLow;
    int16_t m_sWaveLinkOptions;
    uint32_t m_dwChannel;
    int IsMultiChannel() const { return (m_sWaveLinkOptions & F_WAVELINK_MULTICHANNEL) != 0; }
};

class CSourceRegionList : public CList {
public:
    CSourceRegion* GetHead() { return (CSourceRegion*)CList::GetHead(); }
    CSourceRegion* RemoveHead() { return (CSourceRegion*)CList::RemoveHead(); }
};

class CInstrument : public CListItem {
public:
    CInstrument();
    ~CInstrument();
    CInstrument* GetNext() { return (CInstrument*)CListItem::GetNext(); }
    void SetSampleRate(uint32_t dwSampleRate);
    CSourceRegion* ScanForRegion(uint32_t dwNoteValue, uint32_t dwVelocity, CSourceRegion* pRegion = nullptr);
    CSourceRegionList m_RegionList;
    uint32_t m_dwProgram;
};

class CInstrumentList : public CList {
public:
    CInstrument* GetHead() { return (CInstrument*)CList::GetHead(); }
    CInstrument* RemoveHead() { return (CInstrument*)CList::RemoveHead(); }
};

#define WAVE_HASH_SIZE 31
#define INSTRUMENT_HASH_SIZE 31

class CInstManager {
public:
    CInstManager();
    ~CInstManager();
    CInstrument* GetInstrument(uint32_t dwPatch, uint32_t dwKey, uint32_t dwVelocity);
    void SetSampleRate(uint32_t dwSampleRate);
    // pvData is taken over when *pbFree comes back FALSE (waves keep pointing into it).
    int32_t Download(void** phDownload, void* pvData, int* pbFree);

private:
    int32_t DownloadInstrument(void** phDownload, _DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], void* pvData,
                               int fNewFormat);
    int32_t DownloadWave(void** phDownload, _DMUS_DOWNLOADINFO* pInfo, void* pvOffsetTable[], void* pvData);
    CInstrumentList m_InstrumentList[INSTRUMENT_HASH_SIZE];
    CWavePool m_WavePool[WAVE_HASH_SIZE];
    CWavePool m_FreeWavePool;
    uint32_t m_dwSampleRate;

public:
    uint32_t m_dwSynthMemUse;

    // player extensions, not in wdmaud, for sound sets the GS synth can't play in full.
    // both are set before anything is downloaded.
    CInstrument* GetAnyDrumKit(uint32_t dwProgram, uint32_t dwKey, uint32_t dwVelocity);
    int m_fDefaultArticulation = 0; // regions without an articulation get the default one
    int m_fAnyDrumKit = 0;          // a missing drum kit falls back to one in another bank
};

// MIDI event lists. The free list is shared by every recorder and grows without a
// cap (operator new when empty), so a black midi only costs memory here.
class CMIDIData : public CListItem {
public:
    CMIDIData() : m_stTime(0), m_lData(0) {}
    CMIDIData* GetNext() { return (CMIDIData*)CListItem::GetNext(); }
    STIME m_stTime;
    int32_t m_lData;
};

class CMIDIDataList : public CList {
public:
    CMIDIData* GetHead() { return (CMIDIData*)CList::GetHead(); }
    CMIDIData* RemoveHead() { return (CMIDIData*)CList::RemoveHead(); }
};

class CMIDIRecorder {
public:
    CMIDIRecorder();
    ~CMIDIRecorder();
    int FlushMIDI(STIME stTime);
    int ClearMIDI(STIME stTime);
    int RecordMIDI(STIME stTime, int32_t lData);
    int RecordMIDINote(STIME stTime, int32_t lData);
    int32_t GetData(STIME stTime);
    static VREL VelocityToVolume(uint16_t nVelocity) { return m_vrMIDIToVREL[nVelocity]; }

    static const VREL m_vrMIDIToVREL[128];
    static const VREL m_vrMIDIPercentToVREL[128];
    static CMIDIDataList m_sFreeList;

private:
    static uint32_t m_sUsageCount;

protected:
    CMIDIDataList m_EventList;
    STIME m_stCurrentTime;
    int32_t m_lCurrentData;
};

class CNote {
public:
    STIME m_stTime;
    uint8_t m_bPart;
    uint8_t m_bKey;
    uint8_t m_bVelocity;
};

// fake "note" commands queued with the notes so they run in timestamp order
const uint8_t NOTE_PROGRAMCHANGE = 0xF1;
const uint8_t NOTE_CC_BANKSELECTH = 0xF2;
const uint8_t NOTE_CC_BANKSELECTL = 0xF3;
const uint8_t NOTE_CC_POLYMODE = 0xF4;
const uint8_t NOTE_CC_MONOMODE = 0xF5;
const uint8_t NOTE_CC_RPN_MSB = 0xF6;
const uint8_t NOTE_CC_RPN_LSB = 0xF7;
const uint8_t NOTE_CC_NRPN = 0xF8;
const uint8_t NOTE_CC_DATAENTRYLSB = 0xF9;
const uint8_t NOTE_CC_DATAENTRYMSB = 0xFA;
const uint8_t NOTE_ASSIGNRECEIVE = 0xFB;
const uint8_t NOTE_MASTERVOLUME = 0xFC;
const uint8_t NOTE_SOUNDSOFF = 0xFD;
const uint8_t NOTE_SUSTAIN = 0xFE;
const uint8_t NOTE_ALLOFF = 0xFF;

class CNoteIn : public CMIDIRecorder {
public:
    void FlushMIDI(STIME stTime);
    int RecordNote(STIME stTime, CNote* pNote);
    int RecordEvent(STIME stTime, uint32_t dwPart, uint32_t dwCommand, uint8_t bData);
    int GetNote(STIME stTime, CNote* pNote);
};

class CModWheelIn : public CMIDIRecorder {
public:
    uint32_t GetModulation(STIME stTime) { return (uint32_t)GetData(stTime); }
};

class CPitchBendIn : public CMIDIRecorder {
public:
    CPitchBendIn();
    PREL GetPitch(STIME stTime);
    PREL m_prRange; // not timestamped, takes effect immediately
};

class CVolumeIn : public CMIDIRecorder {
public:
    CVolumeIn();
    VREL GetVolume(STIME stTime) { return m_vrMIDIToVREL[GetData(stTime)]; }
};

class CExpressionIn : public CMIDIRecorder {
public:
    CExpressionIn();
    VREL GetVolume(STIME stTime) { return m_vrMIDIToVREL[GetData(stTime)]; }
};

class CPanIn : public CMIDIRecorder {
public:
    CPanIn();
    int32_t GetPan(STIME stTime) { return GetData(stTime); }
};

class CPressureIn : public CMIDIRecorder {
public:
    uint32_t GetPressure(STIME stTime) { return (uint32_t)GetData(stTime); }
};

class CReverbIn : public CMIDIRecorder {
public:
    CReverbIn();
    VREL GetVolume(STIME stTime) { return m_vrMIDIPercentToVREL[GetData(stTime)]; }
};

class CChorusIn : public CMIDIRecorder {
public:
    VREL GetVolume(STIME stTime) { return m_vrMIDIPercentToVREL[GetData(stTime)]; }
};

class CCutOffFreqIn : public CMIDIRecorder {
public:
    CCutOffFreqIn();
    uint32_t GetFrequency(STIME stTime) { return (uint32_t)GetData(stTime); }
};

class CVoiceLFO {
public:
    CVoiceLFO();
    static void Init();
    STIME StartVoice(CSourceLFO* pSource, STIME stStartTime, CModWheelIn* pModWheelIn, CPressureIn* pPressureIn);
    VREL GetVolume(STIME stTime, STIME* pstTime);
    PREL GetPitch(STIME stTime, STIME* pstTime);

private:
    int32_t GetLevel(STIME stTime, STIME* pstTime);
    CSourceLFO m_Source;
    STIME m_stStartTime;
    CModWheelIn* m_pModWheelIn;
    STIME m_stRepeatTime;
    static int16_t m_snSineTable[256];
    CPressureIn* m_pPressureIn;
    int m_bEnable;
};

class CVoiceEG {
public:
    static void Init();
    CVoiceEG();
    STIME StartVoice(CSourceEG* pSource, STIME stStartTime, uint16_t nKey, uint16_t nVelocity, STIME stMinAttack);
    void StopVoice(STIME stTime);
    void QuickStopVoice(STIME stTime, uint32_t dwSampleRate);
    VREL GetVolume(STIME stTime, STIME* pstTime);
    PREL GetPitch(STIME stTime, STIME* pstTime);
    int InRelease(STIME stTime) { return m_bEnable && stTime > m_stStopTime; }

    int m_bEnable;

private:
    int32_t GetLevel(STIME stTime, STIME* pstTime, int fVolume);
    CSourceEG m_Source;
    STIME m_stStartTime;
    STIME m_stStopTime;
    static int16_t m_snAttackTable[201];
};

class CDigitalAudio {
public:
    CDigitalAudio();
    void ClearVoice();
    STIME StartVoice(CSynth* pSynth, CSourceSample* pSample, PREL prBasePitch, int32_t lKey);
    int Mix(int16_t** ppBuffers, uint32_t dwBufferCount, uint32_t dwInterleaved, uint32_t dwLength,
            VREL vrMaxVolumeDelta, VFRACT vfNewVolume[], VFRACT vfLastVolume[], PREL prPitch, uint32_t dwIsFiltered,
            COEFF cfK, COEFF cfB1, COEFF cfB2);
    void BreakLoop() { m_bOneShot = 1; }

    static void Init();
    static PFRACT PRELToPFRACT(PREL prPitch);
    static VFRACT VRELToVFRACT(VREL vrVolume);

private:
    uint32_t Mix8(int16_t* pBuffer, uint32_t dwLength, uint32_t dwDeltaPeriod, VFRACT vfDeltaLVolume,
                  VFRACT vfDeltaRVolume, VFRACT vfLastVolume[], PFRACT pfDeltaPitch, PFRACT pfSampleLength,
                  PFRACT pfLoopLength);
    uint32_t Mix16(int16_t* pBuffer, uint32_t dwLength, uint32_t dwDeltaPeriod, VFRACT vfDeltaLVolume,
                   VFRACT vfDeltaRVolume, VFRACT vfLastVolume[], PFRACT pfDeltaPitch, PFRACT pfSampleLength,
                   PFRACT pfLoopLength);
    void BeforeBigSampleMix();
    void AfterBigSampleMix();

    CSourceSample m_Source;
    CSynth* m_pSynth;

    static PFRACT m_spfCents[201];
    static PFRACT m_spfSemiTones[97];
    static VFRACT m_svfDbToVolume[(MAXDB - MINDB) * 10 + 1];

    int16_t* m_pnWave;
    PFRACT m_pfBasePitch;
    PFRACT m_pfLastPitch;
    PREL m_prLastPitch;
    PFRACT m_pfLastSample;
    PFRACT m_pfLoopStart;
    PFRACT m_pfLoopEnd;
    PFRACT m_pfSampleLength;
    int m_fElGrande;
    uint64_t m_ullLastSample;
    uint64_t m_ullLoopStart;
    uint64_t m_ullLoopEnd;
    uint64_t m_ullSampleLength;
    uint32_t m_dwAddressUpper;
    int m_bOneShot;
    COEFF m_cfLastK;
    COEFF m_cfLastB1;
    COEFF m_cfLastB2;
    int32_t m_lPrevSample;
    int32_t m_lPrevPrevSample;
};

class CVoice : public CListItem {
public:
    CVoice();
    CVoice* GetNext() { return (CVoice*)CListItem::GetNext(); }
    int StartVoice(CSynth* pSynth, CSourceRegion* pRegion, STIME stStartTime, CModWheelIn* pModWheelIn,
                   CPitchBendIn* pPitchBendIn, CExpressionIn* pExpressionIn, CVolumeIn* pVolumeIn, CPanIn* pPanIn,
                   CPressureIn* pPressureIn, CReverbIn* pReverbSend, CChorusIn* pChorusSend,
                   CCutOffFreqIn* pCCutOffFreqIn, CBusIds* pBusIds, uint16_t nKey, uint16_t nVelocity, VREL vrVolume,
                   PREL prPitch);
    static void Init();
    void StopVoice(STIME stTime);
    void QuickStopVoice(STIME stTime);
    void ClearVoice();
    void GetNewPitch(STIME stTime, PREL& prPitch);
    void GetNewVolume(STIME stTime, VREL& vrVolume, VREL& vrVolumeL, VREL& vrVolumeR, VREL& vrVolumeReverb,
                      VREL& vrVolumeChorus);
    void GetNewCoeff(STIME stTime, PREL prCutOff, COEFF& cfK, COEFF& cfB1, COEFF& cfB2);
    uint32_t Mix(int16_t** ppvBuffer, uint32_t dwBufferFlags, uint32_t dwLength, STIME stStart, STIME stEnd);

private:
    static VREL m_svrPanToVREL[128];
    CVoiceLFO m_LFO;
    CVoiceEG m_PitchEG;
    CVoiceEG m_VolumeEG;
    CDigitalAudio m_DigitalAudio;
    CPitchBendIn* m_pPitchBendIn;
    CExpressionIn* m_pExpressionIn;
    CVolumeIn* m_pVolumeIn;
    CPanIn* m_pPanIn;
    CReverbIn* m_pReverbSend;
    CChorusIn* m_pChorusSend;
    CCutOffFreqIn* m_CCutOffFreqIn;
    CSynth* m_pSynth;
    STIME m_stMixTime;
    STIME m_stLastMix;
    int32_t m_lDefaultPan;
    PREL m_prLastCutOff;

public:
    uint32_t m_dwNoteID;
    STIME m_stStartTime;
    STIME m_stStopTime;
    STIME m_stWaveStopTime;
    int m_fInUse;
    int m_fNoteOn;
    int m_fTag;
    VREL m_vrVolume;
    int m_fSustainOn;
    uint16_t m_nPart;
    uint16_t m_nKey;
    int m_fAllowOverlap;
    uint32_t m_dwGroup;
    uint32_t m_dwProgram;
    uint32_t m_dwPriority;
    CControlLogic* m_pControl;
    uint32_t m_dwVoiceId;
    CSourceRegion* m_pRegion;
    CSourceFilter m_Filter; // only m_prCutoff is consulted; MSGS never downloads a filter
    CVoiceLFO m_LFO2;
    CBusIds m_BusIds;
    uint32_t m_dwLoopType;
    int m_fIgnorePan;
    VREL m_vrLastVolume[MAX_DAUD_CHAN];
    VREL m_vrBaseVolume[MAX_DAUD_CHAN];
    VFRACT m_vfLastVolume[MAX_DAUD_CHAN];
};

class CVoiceList : public CList {
public:
    CVoice* GetHead() { return (CVoice*)CList::GetHead(); }
    CVoice* RemoveHead() { return (CVoice*)CList::RemoveHead(); }
};

#define MAX_NUM_VOICES 32
#define NUM_EXTRA_VOICES 8

class CControlLogic {
public:
    CControlLogic();
    ~CControlLogic();
    void Init(CInstManager* pInstruments, CSynth* pSynth);
    void Flush(STIME stTime);
    int RecordMIDI(STIME stTime, uint8_t bStatus, uint8_t bData1, uint8_t bData2);
    int32_t RecordSysEx(uint32_t dwSysExLength, const uint8_t* pSysExData, STIME stTime);
    void QueueNotes(STIME stStartTime, STIME stEndTime);
    void ClearMIDI(STIME stEndTime);
    void SetGainAdjust(VREL vrGainAdjust) { m_vrGainAdjust = vrGainAdjust; }

    CSynth* m_pSynth;

private:
    void GMReset();
    CInstManager* m_pInstruments;
    CNoteIn m_Notes;
    CModWheelIn m_ModWheel[16];
    CPitchBendIn m_PitchBend[16];
    CVolumeIn m_Volume[16];
    CExpressionIn m_Expression[16];
    CPanIn m_Pan[16];
    CReverbIn m_ReverbSends[16];
    CChorusIn m_ChorusSends[16];
    CCutOffFreqIn m_CutOffFreqCC[16];
    int m_fSustain[16];
    int16_t m_nCurrentRPN[16];
    uint8_t m_bBankH[16];
    uint8_t m_bBankL[16];
    uint32_t m_dwProgram[16];
    int m_fEmpty;
    VREL m_vrGainAdjust;
    uint32_t m_dwPriority[16];
    int m_fXGActive;
    int m_fGSActive;
    uint16_t m_nData[16];
    VREL m_vrMasterVolume;
    PREL m_prFineTune[16];
    PREL m_prScaleTune[16][12];
    PREL m_prCoarseTune[16];
    uint8_t m_bPartToChannel[16];
    uint8_t m_bDrums[16];
    int m_fMono[16];
    CPressureIn m_Pressure[16];
    CBusIds m_BusIds[16];
};

#define MAX_CHANNEL_GROUPS 1000

class CSynth {
    friend class CControlLogic;

public:
    CSynth();
    ~CSynth();
    int32_t SetStereoMode(uint32_t dwBufferFlags);
    int32_t SetSampleRate(uint32_t dwSampleRate);
    int32_t Activate(uint32_t dwSampleRate, uint32_t dwBufferFlags);
    int32_t PlayBuffer(STIME stTime, const uint8_t* lpBuffer, uint32_t cbBuffer, uint32_t ulCable);
    int32_t SetNumChannelGroups(uint32_t dwCableCount);
    void SetGainAdjust(VREL vrGainAdjust);
    int32_t Open(uint32_t dwCableCount, uint32_t dwVoices, int fReverb);
    int32_t Close();
    int32_t AllNotesOff();
    int32_t SetMaxVoices(int16_t nMaxVoices, int16_t nTempVoices);
    void Mix(int16_t** ppvBuffer, uint32_t* pdwIDs, uint32_t* pdwFuncIDs, int32_t* plPitchBends,
             uint32_t dwBufferCount, uint32_t dwBufferFlags, uint32_t dwLength, int64_t llPosition);
    bool BusIDToFunctionID(uint32_t dwBusID, uint32_t* pdwFunctionID, int32_t* plPitchBends, uint32_t* pdwIndex);
    // player helper, not in wdmaud
    bool IsIdle() const { return m_VoicesInUse.IsEmpty(); }

private:
    void StealNotes(STIME stTime);
    int16_t ChangeVoiceCount(CVoiceList* pList, int16_t nOld, int16_t nCount);
    CVoice* OldestVoice();
    void QueueVoice(CVoice* pVoice);
    CVoice* StealVoice(uint32_t dwPriority);

    uint32_t* m_pdwBusIDs;
    uint32_t* m_pdwFuncIDs;
    int32_t* m_plPitchBends;
    uint32_t m_dwBufferCount;
    STIME m_stLastTime;
    CVoiceList m_VoicesFree;
    CVoiceList m_VoicesExtra;
    CVoiceList m_VoicesInUse;
    int16_t m_nMaxVoices;
    int16_t m_nExtraVoices;

public:
    VREL m_vrGainAdjust;
    int m_fAllowPanWhilePlayingNote;
    int m_fAllowVolumeChangeWhilePlayingNote;
    STIME m_stMinSpan;
    STIME m_stMaxSpan;
    uint32_t m_dwSampleRate;
    uint32_t m_dwStereo;
    CInstManager m_Instruments;
    CControlLogic** m_ppControl;
    uint32_t m_dwControlCount;
};

#endif
