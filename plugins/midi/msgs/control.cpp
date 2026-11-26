// CControlLogic (dmsynth control.cpp), checked against wdmaud.drv:
// ctor 18002a6a0, GMReset 18002b170, QueueNotes 18002b248, RecordMIDI 18002bf7c,
// RecordSysEx 18002c4e4, ClearMIDI 18002ac94, Flush 18002af70.

#include "synth.h"

CBusIds::CBusIds()
{
    m_dwBusIds[0] = DSBUSID_LEFT;
    m_dwBusIds[1] = DSBUSID_RIGHT;
    m_dwBusIds[2] = DSBUSID_REVERB_SEND;
    m_dwBusIds[3] = DSBUSID_CHORUS_SEND;
    m_dwBusCount = 4;
}

CControlLogic::CControlLogic()
{
    m_pSynth = nullptr;
    m_pInstruments = nullptr;
    GMReset();
    m_fGSActive = 0;
    m_fXGActive = 0;
    for (int nIndex = 0; nIndex < 16; nIndex++) {
        m_fSustain[nIndex] = 0;
        m_dwProgram[nIndex] = 0;
    }
    m_fEmpty = 1;
    m_vrGainAdjust = 0;
}

CControlLogic::~CControlLogic() {}

void CControlLogic::GMReset()
{
    static const int nPartToChannel[16] = {9, 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15};
    for (int nX = 0; nX < 16; nX++) {
        m_nData[nX] = 0;
        m_prFineTune[nX] = 0;
        m_bDrums[nX] = 0;
        for (int nY = 0; nY < 12; nY++)
            m_prScaleTune[nX][nY] = 0;
        m_nCurrentRPN[nX] = (int16_t)0x3FFF;
        m_prCoarseTune[nX] = 0;
        m_bPartToChannel[nX] = (uint8_t)nPartToChannel[nX];
        m_fMono[nX] = 0;
        // DAUD_STANDARD_VOICE_PRIORITY + (16 - part) * DAUD_CHAN15_VOICE_PRIORITY_OFFSET
        m_dwPriority[nX] = 0x80000000u + (uint32_t)(16 - nX);
        m_bBankH[nX] = 0;
        m_bBankL[nX] = 0;
    }
    m_bDrums[0] = 1;
    m_vrMasterVolume = 0;
    m_fGSActive = 0;
    m_fXGActive = 0;
}

// wdmaud inlines this into CSynth::SetNumChannelGroups; the control logic's own gain
// adjust copy is never read by the mixer (CVoice uses CSynth::m_vrGainAdjust).
void CControlLogic::Init(CInstManager* pInstruments, CSynth* pSynth)
{
    m_pSynth = pSynth;
    m_pInstruments = pInstruments;
    m_vrGainAdjust = 0;
    CVoice::Init();
}

void CControlLogic::ClearMIDI(STIME stEndTime)
{
    if (!m_fEmpty) {
        m_fEmpty = 1;
        for (int dwIndex = 0; dwIndex < 16; dwIndex++) {
            m_fEmpty = m_ModWheel[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_PitchBend[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_Volume[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_Expression[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_Pan[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_Pressure[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_ReverbSends[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_ChorusSends[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
            m_fEmpty = m_CutOffFreqCC[dwIndex].ClearMIDI(stEndTime) && m_fEmpty;
        }
    }
}

void CControlLogic::QueueNotes(STIME stStartTime, STIME stEndTime)
{
    // wdmaud keeps this counter as a global shared by all control logics
    static uint32_t sdwNoteID = 0;
    CNote note;
    while (m_Notes.GetNote(stEndTime, &note)) {
        if (note.m_stTime < stStartTime)
            note.m_stTime = stStartTime; // late note, play it now

        if (note.m_bKey > 0x7F) {
            int32_t lTemp;
            uint32_t dwPart = note.m_bPart;
            uint32_t dwCommand = note.m_bKey;
            uint8_t bData = note.m_bVelocity;
            switch (dwCommand) {
            case NOTE_PROGRAMCHANGE:
                m_dwProgram[dwPart] = bData | (m_bBankH[dwPart] << 16) | (m_bBankL[dwPart] << 8);
                break;
            case NOTE_CC_BANKSELECTH:
                m_bBankH[dwPart] = bData;
                break;
            case NOTE_CC_BANKSELECTL:
                m_bBankL[dwPart] = bData;
                break;
            case NOTE_CC_POLYMODE:
                m_fMono[dwPart] = 0;
                break;
            case NOTE_CC_MONOMODE:
                m_fMono[dwPart] = 1;
                break;
            case NOTE_CC_RPN_MSB:
                m_nCurrentRPN[dwPart] = (int16_t)((m_nCurrentRPN[dwPart] & 0x7f) + (bData << 7));
                break;
            case NOTE_CC_RPN_LSB:
                m_nCurrentRPN[dwPart] = (int16_t)((m_nCurrentRPN[dwPart] & 0x3f80) + bData);
                break;
            case NOTE_CC_NRPN:
                m_nCurrentRPN[dwPart] = 0x3FFF;
                break;
            case NOTE_CC_DATAENTRYLSB:
                m_nData[dwPart] &= ~0x7F;
                m_nData[dwPart] |= bData;
                if (m_nCurrentRPN[dwPart] == RPN_FINETUNE) {
                    lTemp = m_nData[dwPart];
                    lTemp -= 8192;
                    lTemp *= 100;
                    lTemp /= 8192;
                    m_prFineTune[dwPart] = lTemp;
                }
                break;
            case NOTE_CC_DATAENTRYMSB:
                m_nData[dwPart] &= ~(0x7F << 7);
                m_nData[dwPart] |= bData << 7;
                switch (m_nCurrentRPN[dwPart]) {
                case RPN_PITCHBEND:
                    m_PitchBend[dwPart].m_prRange = bData * 100;
                    break;
                case RPN_FINETUNE:
                    lTemp = m_nData[dwPart];
                    lTemp -= 8192;
                    lTemp *= 100;
                    lTemp /= 8192;
                    m_prFineTune[dwPart] = lTemp;
                    break;
                case RPN_COARSETUNE:
                    m_prCoarseTune[dwPart] = 100 * (bData - 64);
                    break;
                }
                break;
            case NOTE_SUSTAIN:
                m_fSustain[dwPart] = bData;
                if (bData == 0) {
                    for (CVoice* pVoice = m_pSynth->m_VoicesInUse.GetHead(); pVoice != nullptr;
                         pVoice = pVoice->GetNext()) {
                        if (pVoice->m_fSustainOn && pVoice->m_nPart == dwPart && pVoice->m_pControl == this)
                            pVoice->StopVoice(note.m_stTime);
                    }
                }
                break;
            case NOTE_ALLOFF:
                for (CVoice* pVoice = m_pSynth->m_VoicesInUse.GetHead(); pVoice != nullptr;
                     pVoice = pVoice->GetNext()) {
                    if (pVoice->m_fNoteOn && !pVoice->m_fSustainOn && pVoice->m_nPart == dwPart &&
                        pVoice->m_pControl == this) {
                        if (m_fSustain[dwPart])
                            pVoice->m_fSustainOn = 1;
                        else
                            pVoice->StopVoice(note.m_stTime);
                    }
                }
                break;
            case NOTE_SOUNDSOFF:
                for (CVoice* pVoice = m_pSynth->m_VoicesInUse.GetHead(); pVoice != nullptr;
                     pVoice = pVoice->GetNext()) {
                    if (pVoice->m_nPart == dwPart && pVoice->m_pControl == this)
                        pVoice->QuickStopVoice(note.m_stTime);
                }
                break;
            case NOTE_ASSIGNRECEIVE:
                m_bPartToChannel[dwPart] = bData;
                break;
            case NOTE_MASTERVOLUME:
                m_vrMasterVolume = CMIDIRecorder::VelocityToVolume(bData);
                break;
            }
        } else if (note.m_bVelocity == 0) {
            uint16_t nPart = note.m_bPart;
            uint32_t dwNoteID = 0; // all voices (layers) of one note share an id
            for (CVoice* pVoice = m_pSynth->m_VoicesInUse.GetHead(); pVoice != nullptr; pVoice = pVoice->GetNext()) {
                if (pVoice->m_fNoteOn && !pVoice->m_fSustainOn && pVoice->m_nKey == note.m_bKey &&
                    pVoice->m_nPart == nPart && pVoice->m_pControl == this) {
                    if (!dwNoteID || dwNoteID == pVoice->m_dwNoteID) {
                        dwNoteID = pVoice->m_dwNoteID;
                        if (m_fSustain[nPart])
                            pVoice->m_fSustainOn = 1;
                        else
                            pVoice->StopVoice(note.m_stTime);
                    }
                }
            }
        } else {
            uint32_t dwProgram = m_dwProgram[note.m_bPart];
            if (m_bDrums[note.m_bPart])
                dwProgram |= F_INSTRUMENT_DRUMS;
            if (m_fMono[note.m_bPart]) {
                uint16_t nPart = note.m_bPart;
                for (CVoice* pVoice = m_pSynth->m_VoicesInUse.GetHead(); pVoice != nullptr;
                     pVoice = pVoice->GetNext()) {
                    if (pVoice->m_fNoteOn && pVoice->m_nPart == nPart && pVoice->m_pControl == this)
                        pVoice->StopVoice(note.m_stTime);
                }
            }
            CInstrument* pInstrument = m_pInstruments->GetInstrument(dwProgram, note.m_bKey, note.m_bVelocity);
            if (!pInstrument) {
                if (dwProgram & F_INSTRUMENT_DRUMS) {
                    uint32_t dwAsked = dwProgram;
                    dwProgram = F_INSTRUMENT_DRUMS;
                    pInstrument = m_pInstruments->GetInstrument(dwProgram, note.m_bKey, note.m_bVelocity);
                    // player extension, not in wdmaud, which plays nothing here
                    if (!pInstrument && m_pInstruments->m_fAnyDrumKit) {
                        pInstrument = m_pInstruments->GetAnyDrumKit(dwAsked, note.m_bKey, note.m_bVelocity);
                        if (pInstrument)
                            dwProgram = pInstrument->m_dwProgram;
                    }
                } else if (m_fXGActive) {
                    if ((dwProgram & 0x7F0000) == 0x7F0000) {
                        dwProgram &= 0x7F007F;
                        pInstrument = m_pInstruments->GetInstrument(dwProgram, note.m_bKey, note.m_bVelocity);
                        if (!pInstrument) {
                            dwProgram = 0x7F0000;
                            pInstrument = m_pInstruments->GetInstrument(dwProgram, note.m_bKey, note.m_bVelocity);
                        }
                    } else {
                        dwProgram &= 0x7F;
                        pInstrument = m_pInstruments->GetInstrument(dwProgram, note.m_bKey, note.m_bVelocity);
                    }
                }
            }
            if (pInstrument != nullptr) {
                CSourceRegion* pRegion = nullptr;
                sdwNoteID++;
                while ((pRegion = pInstrument->ScanForRegion(note.m_bKey, note.m_bVelocity, pRegion)) != nullptr) {
                    uint16_t nPart = note.m_bPart;
                    CVoice* pVoice = m_pSynth->m_VoicesInUse.GetHead();
                    if (!pRegion->m_bAllowOverlap) {
                        for (; pVoice != nullptr; pVoice = pVoice->GetNext()) {
                            if (pVoice->m_nPart == nPart && pVoice->m_nKey == note.m_bKey &&
                                pVoice->m_pControl == this && pVoice->m_pRegion == pRegion)
                                pVoice->QuickStopVoice(note.m_stTime);
                        }
                    }
                    if (pRegion->m_bGroup != 0) {
                        for (pVoice = m_pSynth->m_VoicesInUse.GetHead(); pVoice != nullptr;
                             pVoice = pVoice->GetNext()) {
                            if (pVoice->m_dwGroup == pRegion->m_bGroup && pVoice->m_nPart == nPart &&
                                pVoice->m_dwProgram == dwProgram && pVoice->m_pControl == this)
                                pVoice->QuickStopVoice(note.m_stTime);
                        }
                    }
                    pVoice = m_pSynth->m_VoicesFree.RemoveHead();
                    if (pVoice == nullptr)
                        pVoice = m_pSynth->m_VoicesExtra.RemoveHead();
                    if (pVoice == nullptr) {
                        pVoice = m_pSynth->StealVoice(m_dwPriority[nPart]);
                        if (pVoice)
                            pVoice->m_dwVoiceId = 0xffffffff;
                    }
                    if (pVoice != nullptr) {
                        PREL prPitch = m_prFineTune[nPart] + m_prScaleTune[nPart][note.m_bKey % 12];
                        if (!m_bDrums[nPart]) {
                            if (m_fXGActive) {
                                if ((dwProgram & 0x7F0000) != 0x7F0000)
                                    prPitch += m_prCoarseTune[nPart];
                            } else {
                                prPitch += m_prCoarseTune[nPart];
                            }
                        }
                        pVoice->m_nKey = note.m_bKey;
                        pVoice->m_nPart = nPart;
                        pVoice->m_dwProgram = dwProgram;
                        pVoice->m_dwPriority = m_dwPriority[nPart];
                        pVoice->m_pControl = this;
                        pVoice->m_pRegion = pRegion;
                        pVoice->m_dwNoteID = sdwNoteID;
                        if (pVoice->StartVoice(m_pSynth, pRegion, note.m_stTime, &m_ModWheel[nPart],
                                               &m_PitchBend[nPart], &m_Expression[nPart], &m_Volume[nPart],
                                               &m_Pan[nPart], &m_Pressure[nPart], &m_ReverbSends[nPart],
                                               &m_ChorusSends[nPart], &m_CutOffFreqCC[nPart], &m_BusIds[nPart],
                                               note.m_bKey, note.m_bVelocity, m_vrMasterVolume, prPitch)) {
                            pVoice->m_fInUse = 1;
                            m_pSynth->QueueVoice(pVoice);
                        } else {
                            m_pSynth->m_VoicesFree.AddHead(pVoice);
                        }
                    }
                }
            }
        }
    }
}

// only ever called with 0, which turns every pending note into a note-off due now and
// drops every pending controller event (see CMIDIRecorder::FlushMIDI).
void CControlLogic::Flush(STIME stTime)
{
    if (!m_fEmpty) {
        m_fEmpty = 1;
        for (int dwIndex = 0; dwIndex < 16; dwIndex++) {
            m_fEmpty = m_ModWheel[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_PitchBend[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_Volume[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_Expression[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_Pan[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_Pressure[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_ReverbSends[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_ChorusSends[dwIndex].FlushMIDI(stTime) && m_fEmpty;
            m_fEmpty = m_CutOffFreqCC[dwIndex].FlushMIDI(stTime) && m_fEmpty;
        }
        m_Notes.FlushMIDI(stTime);
    }
}

int CControlLogic::RecordMIDI(STIME stTime, uint8_t bStatus, uint8_t bData1, uint8_t bData2)
{
    uint16_t nPreChannel = bStatus & 0xF;
    CNote note;
    bStatus = bStatus & 0xF0;
    int bReturn = 1;
    for (uint16_t nPart = 0; nPart < 16; nPart++) {
        if (nPreChannel != m_bPartToChannel[nPart])
            continue;
        switch (bStatus) {
        case MIDI_NOTEOFF:
            bData2 = 0;
            // fall through
        case MIDI_NOTEON:
            note.m_bPart = (uint8_t)nPart;
            note.m_bKey = bData1;
            note.m_bVelocity = bData2;
            bReturn = m_Notes.RecordNote(stTime, &note);
            break;
        case MIDI_CCHANGE:
            switch (bData1) {
            // wdmaud only accepts bank select while GS mode is on (a GS reset sysex was
            // received). dmsynth takes it unconditionally.
            case CC_BANKSELECTH:
                if (m_fGSActive)
                    bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_BANKSELECTH, bData2);
                break;
            case CC_BANKSELECTL:
                if (m_fGSActive)
                    bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_BANKSELECTL, bData2);
                break;
            case CC_MODWHEEL:
                m_fEmpty = 0;
                bReturn = m_ModWheel[nPart].RecordMIDI(stTime, bData2);
                break;
            case CC_VOLUME:
                m_fEmpty = 0;
                bReturn = m_Volume[nPart].RecordMIDI(stTime, bData2);
                break;
            case CC_PAN:
                m_fEmpty = 0;
                bReturn = m_Pan[nPart].RecordMIDI(stTime, bData2);
                break;
            case CC_EXPRESSION:
                m_fEmpty = 0;
                bReturn = m_Expression[nPart].RecordMIDI(stTime, bData2);
                break;
            case CC_RESETALL:
                m_fEmpty = 0;
                if (bData2) {
                    bReturn = bReturn && m_Volume[nPart].RecordMIDI(stTime, 100);
                    bReturn = bReturn && m_Pan[nPart].RecordMIDI(stTime, 64);
                }
                bReturn = bReturn && m_Expression[nPart].RecordMIDI(stTime, 127);
                bReturn = bReturn && m_PitchBend[nPart].RecordMIDI(stTime, 0x2000);
                bReturn = bReturn && m_ModWheel[nPart].RecordMIDI(stTime, 0);
                bReturn = bReturn && m_Pressure[nPart].RecordMIDI(stTime, 0);
                bReturn = bReturn && m_ReverbSends[nPart].RecordMIDI(stTime, 40);
                bReturn = bReturn && m_ChorusSends[nPart].RecordMIDI(stTime, 0);
                bReturn = bReturn && m_CutOffFreqCC[nPart].RecordMIDI(stTime, 64);
                bData2 = 0;
                // fall through into sustain off
            case CC_SUSTAIN:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_SUSTAIN, bData2);
                break;
            case CC_ALLSOUNDSOFF:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_SOUNDSOFF, 0);
                break;
            case CC_ALLNOTESOFF:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_ALLOFF, 0);
                break;
            case CC_DATAENTRYMSB:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_DATAENTRYMSB, bData2);
                break;
            case CC_DATAENTRYLSB:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_DATAENTRYLSB, bData2);
                break;
            case CC_NRPN_LSB:
            case CC_NRPN_MSB:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_NRPN, bData2);
                break;
            case CC_RPN_LSB:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_RPN_LSB, bData2);
                break;
            case CC_RPN_MSB:
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_CC_RPN_MSB, bData2);
                break;
            case CC_MONOMODE:
                m_Notes.RecordEvent(stTime, nPart, NOTE_CC_MONOMODE, bData2);
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_SOUNDSOFF, 0);
                break;
            case CC_POLYMODE:
                m_Notes.RecordEvent(stTime, nPart, NOTE_CC_POLYMODE, bData2);
                bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_SOUNDSOFF, 0);
                break;
            case CC_REVERB:
                m_fEmpty = 0;
                bReturn = m_ReverbSends[nPart].RecordMIDI(stTime, bData2);
                break;
            case CC_CHORUS:
                m_fEmpty = 0;
                bReturn = m_ChorusSends[nPart].RecordMIDI(stTime, bData2);
                break;
            case CC_CUTOFFFREQ:
                m_fEmpty = 0;
                bReturn = m_CutOffFreqCC[nPart].RecordMIDI(stTime, bData2);
                break;
            default:
                break;
            }
            break;
        case MIDI_PCHANGE:
            bReturn = m_Notes.RecordEvent(stTime, nPart, NOTE_PROGRAMCHANGE, bData1);
            break;
        case MIDI_PBEND:
            m_fEmpty = 0;
            bReturn = m_PitchBend[nPart].RecordMIDI(stTime, (int32_t)(uint16_t)((bData2 << 7) | bData1));
            break;
        case MIDI_MTOUCH:
            m_fEmpty = 0;
            bReturn = m_Pressure[nPart].RecordMIDI(stTime, bData1);
            break;
        }
    }
    return bReturn;
}

int32_t CControlLogic::RecordSysEx(uint32_t dwSysExLength, const uint8_t* pSysExData, STIME stTime)
{
    int32_t hSuccess = 0;
    int nPart;
    uint32_t dwAddress;
    int fClearAll = 0;
    int fResetPatches = 0;
    if (dwSysExLength < 6)
        return (int32_t)0x80004005; // E_FAIL
    switch (pSysExData[1]) {
    case 0x7E: // universal non-realtime
        if (pSysExData[3] == 0x09) {
            GMReset();
            fClearAll = 1;
            fResetPatches = 1;
        }
        break;
    case 0x7F: // universal realtime
        if (pSysExData[3] == 0x04 && pSysExData[4] == 1)
            m_Notes.RecordEvent(stTime, 0, NOTE_MASTERVOLUME, pSysExData[6]);
        break;
    case 0x41: // Roland
        if (dwSysExLength < 11)
            return (int32_t)0x80004005;
        if (pSysExData[3] != 0x42 || pSysExData[4] != 0x12)
            break;
        nPart = pSysExData[6] & 0xF;
        dwAddress = (pSysExData[5] << 16) | ((pSysExData[6] & 0xF0) << 8) | pSysExData[7];
        switch (dwAddress) {
        case 0x40007F: // GS reset
            GMReset();
            m_fXGActive = 0;
            fClearAll = 1;
            m_fGSActive = 1;
            fResetPatches = 1;
            break;
        case 0x401002: // receive channel
            if (m_fGSActive && pSysExData[8])
                m_Notes.RecordEvent(stTime, nPart, NOTE_ASSIGNRECEIVE, (uint8_t)(pSysExData[8] - 1));
            break;
        case 0x401015: // use for rhythm part
            if (m_fGSActive) {
                m_bDrums[nPart] = pSysExData[8];
                fClearAll = 1;
            }
            break;
        case 0x401040: // scale tuning
            if (m_fGSActive) {
                for (int nTune = 0; nTune < 12; nTune++) {
                    if (pSysExData[9 + nTune] & 0x80)
                        break;
                    m_prScaleTune[nPart][nTune] = (PREL)pSysExData[8 + nTune] - (PREL)64;
                }
            }
            break;
        }
        break;
    case 0x43: // Yamaha
        if (pSysExData[3] == 0x4C && pSysExData[4] == 0 && pSysExData[5] == 0 && pSysExData[6] == 0x7E &&
            pSysExData[7] == 0) {
            // XG system on
            m_fXGActive = 1;
            m_fGSActive = 0;
            GMReset();
            m_fXGActive = 1;
            m_bDrums[0] = 0;
            m_bBankH[0] = 127;
            fClearAll = 1;
            fResetPatches = 1;
        }
        break;
    }
    if (fClearAll) {
        Flush(0);
        for (nPart = 0; nPart < 16; nPart++) {
            m_Notes.RecordEvent(stTime, nPart, NOTE_SOUNDSOFF, 0);
            m_Notes.RecordEvent(stTime, nPart, NOTE_SUSTAIN, 0);
            m_Volume[nPart].RecordMIDI(stTime, 100);
            m_Pan[nPart].RecordMIDI(stTime, 64);
            m_Expression[nPart].RecordMIDI(stTime, 127);
            m_PitchBend[nPart].RecordMIDI(stTime, 0x2000);
            m_ModWheel[nPart].RecordMIDI(stTime, 0);
            m_Pressure[nPart].RecordMIDI(stTime, 0);
            m_ReverbSends[nPart].RecordMIDI(stTime, 40);
            m_ChorusSends[nPart].RecordMIDI(stTime, 0);
            m_CutOffFreqCC[nPart].RecordMIDI(stTime, 64);
        }
    }
    if (fResetPatches) {
        for (nPart = 0; nPart < 16; nPart++) {
            if (nPart == 0 && m_fXGActive)
                m_Notes.RecordEvent(stTime - 1, nPart, NOTE_CC_BANKSELECTH, 127);
            else
                m_Notes.RecordEvent(stTime - 1, nPart, NOTE_CC_BANKSELECTH, 0);
            m_Notes.RecordEvent(stTime - 1, nPart, NOTE_CC_BANKSELECTL, 0);
            m_Notes.RecordEvent(stTime, nPart, NOTE_PROGRAMCHANGE, 0);
        }
    }
    return hSuccess;
}
