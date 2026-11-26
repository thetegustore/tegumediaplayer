/*
  LICENSE
  -------
Copyright 2005-2013 Nullsoft, Inc.
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright notice,
    this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright notice,
    this list of conditions and the following disclaimer in the documentation
    and/or other materials provided with the distribution.

  * Neither the name of Nullsoft nor the names of its contributors may be used to
    endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

// The part of MilkDrop's plugin shell that the visualizer keeps: its timekeeping and its sound
// analysis. The player owns the window, the device and the audio, and hands each frame's time, size
// and samples to CPlugin::Render.

#ifndef __NULLSOFT_DX9_PLUGIN_SHELL_H__
#define __NULLSOFT_DX9_PLUGIN_SHELL_H__ 1

#include "shell_defines.h"
#include "fft.h"
#include "defines.h"
#include "dx_compat.h"
#include <memory>

#define TIME_HIST_SLOTS 128     // # of slots used if fps > 60.  half this many if fps==30.

typedef struct
{
    float imm[2][3];                        // bass, mids, treble, no damping, for each channel (long-term average is 1)
    float avg[2][3];                        // bass, mids, treble, some damping, for each channel (long-term average is 1)
    float med_avg[2][3];                    // bass, mids, treble, more damping, for each channel (long-term average is 1)
    float long_avg[2][3];                   // bass, mids, treble, heavy damping, for each channel (long-term average is 1)
    float infinite_avg[2][3];               // bass, mids, treble: winamp's average output levels. (1)
    float fWaveform[2][576];                // Not all 576 are valid! - only NUM_WAVEFORM_SAMPLES samples are valid for each channel (note: NUM_WAVEFORM_SAMPLES is declared in shell_defines.h)
    float fSpectrum[2][NUM_FREQUENCIES];    // NUM_FREQUENCIES samples for each channel (note: NUM_FREQUENCIES is declared in shell_defines.h)
} td_soundinfo;                             // ...range is 0 Hz to 22050 Hz, evenly spaced.

class CPluginShell
{
public:
    // GET METHODS
    // ------------------------------------------------------------
    int       GetFrame();          // returns current frame # (starts at zero)
    float     GetTime();           // returns current animation time (in seconds) (starts at zero) (updated once per frame)
    float     GetFps();            // returns current estimate of framerate (frames per second)

    dx_device*   GetDevice() { return m_lpDX.get(); }

protected:
    int          GetWidth()  { return m_width; }   // of the picture the frame draws
    int          GetHeight() { return m_height; }

    td_soundinfo m_sound;                   // a structure always containing the most recent sound analysis information; defined in pluginshell.h.

    CPluginShell();

    // The time of the frame from the player, which stops while playback is paused
    void DoTime(double time);

    // The samples of the frame, 576 for each channel, from -128 to 127
    void AnalyzeNewSound(const float *pWaveL, const float *pWaveR);
    void AlignWaves();

    std::unique_ptr<dx_device> m_lpDX;
    int        m_width;
    int        m_height;
    int        m_frame;
    float      m_time;
    float      m_fps;

private:
    double m_last_raw_time;
    float  m_time_hist[TIME_HIST_SLOTS];		// cumulative
    int    m_time_hist_pos;

    // PRIVATE AUDIO PROCESSING DATA
    FFT   m_fftobj;
    float m_oldwave[2][576];        // for wave alignment
    int   m_prev_align_offset[2];   // for wave alignment
    int   m_align_weights_ready;
};

#endif
