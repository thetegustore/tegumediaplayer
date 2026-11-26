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

#include "plugin.h"
#include "utility.h"
#include "support.h"
#include "defines.h"
#include "shell_defines.h"
#include "milkdrop3/data_files.hpp"
#include "util/file_bytes.hpp"
#include "util/picture_bytes.hpp"
#include "util/utf8.hpp"
#include <assert.h>
#include <locale.h>
#include <process.h>  // for beginthread, etc.
#include <stdio.h>

#define FRAND ((rand() % 7381)/7380.0f)

CPlugin* g_plugin = NULL;

void NSEEL_HOSTSTUB_EnterMutex(){}
void NSEEL_HOSTSTUB_LeaveMutex(){}

#define IsAlphabetChar(x) ((x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z'))
#define IsAlphanumericChar(x) ((x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '.')
#define IsNumericChar(x) (x >= '0' && x <= '9')

const unsigned char LC2UC[256] = {
	0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,
	17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,255,
	33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,
	49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,
	97,98,99,100,101,102,103,104,105,106,107,108,109,110,111,112,
	113,114,115,116,117,118,119,120,121,122,91,92,93,94,95,96,
	97,98,99,100,101,102,103,104,105,106,107,108,109,110,111,112,
	113,114,115,116,117,118,119,120,121,122,123,124,125,126,127,128,
	129,130,131,132,133,134,135,136,137,138,139,140,141,142,143,144,
	145,146,147,148,149,150,151,152,153,154,155,156,157,158,159,160,
	161,162,163,164,165,166,167,168,169,170,171,172,173,174,175,176,
	177,178,179,180,181,182,183,184,185,186,187,188,189,190,191,192,
	193,194,195,196,197,198,199,200,201,202,203,204,205,206,207,208,
	209,210,211,212,213,214,215,216,217,218,219,220,221,222,223,224,
	225,226,227,228,229,230,231,232,233,234,235,236,237,238,239,240,
	241,242,243,244,245,246,247,248,249,250,251,252,253,254,255,
};

int mystrcmpiW(const wchar_t *s1, const wchar_t *s2)
{
	// returns  1 if s1 comes before s2
	// returns  0 if equal
	// returns -1 if s1 comes after s2
	// treats all characters/symbols by their ASCII values,
	//    except that it DOES ignore case.

	int i=0;

	while (LC2UC[s1[i]] == LC2UC[s2[i]] && s1[i] != 0)
		i++;

	//FIX THIS!

	if (s1[i]==0 && s2[i]==0)
		return 0;
	else if (s1[i]==0)
		return -1;
	else if (s2[i]==0)
		return 1;
	else
		return (LC2UC[s1[i]] < LC2UC[s2[i]]) ? -1 : 1;
}

// The data files are built into the plugin
void ReadDataToString(const milkdrop3::data_file& file, char* szDestText, int nMaxBytes, bool bConvertLFsToSpecialChar)
{
    // read in all chars.  Replace char combos:  { 13;  13+10;  10 } with LINEFEED_CONTROL_CHAR, if bConvertLFsToSpecialChar is true.
    int len = 0;
    char prev_ch = 0;
    for (size_t pos = 0; pos < file.size && len < nMaxBytes-4; pos++)
    {
        char orig_ch = (char)file.bytes[pos];
        char ch = orig_ch;
        bool bSkipChar = false;
        if (bConvertLFsToSpecialChar)
        {
            if (ch==10)
            {
                if (prev_ch==13)
                    bSkipChar = true;
                else
                    ch = LINEFEED_CONTROL_CHAR;
            }
            else if (ch==13)
                ch = LINEFEED_CONTROL_CHAR;
        }

        if (!bSkipChar)
            szDestText[len++] = ch;
        prev_ch = orig_ch;
    }
    szDestText[len++] = ' ';   // make sure there is some whitespace after
    szDestText[len] = 0;
}

// The shaders of a set moved to another set, which now owns them
static void ForgetShaders(PShaderSet* sh)
{
    sh->warp.ptr = NULL;
    sh->warp.CT = NULL;
    sh->warp.params.Clear();
    sh->comp.ptr = NULL;
    sh->comp.CT = NULL;
    sh->comp.params.Clear();
}

// for __UpdatePresetList:
volatile HANDLE g_hThread = INVALID_HANDLE_VALUE;  // only r/w from our MAIN thread
volatile bool g_bThreadAlive = false; // set true by MAIN thread, and set false upon exit from 2nd thread.
volatile int  g_bThreadShouldQuit = 0;  // set by MAIN thread to flag 2nd thread that it wants it to exit.
static CRITICAL_SECTION g_cs;

// Presets write their numbers with dots, whatever the user's locale
_locale_t g_use_C_locale = NULL;

CPlugin::CPlugin()
{
    InitializeCriticalSection(&g_cs);
    g_use_C_locale = _create_locale(LC_NUMERIC, "C");
    MyPreInitialize();
}

CPlugin::~CPlugin()
{
    CleanUpMyDX9Stuff(1);
    CleanUpMyNonDx9Stuff();
    _free_locale(g_use_C_locale);
    g_use_C_locale = NULL;
    DeleteCriticalSection(&g_cs);
}

void CPlugin::MyPreInitialize()
{
    // Initialize EVERY data member you've added to CPlugin here;
    //   these will be the default values.

    // CONFIG PANEL SETTINGS THAT WE'VE ADDED (TAB #2)
    m_bInitialPresetSelected    = false;
	m_fBlendTimeUser			= 1.7f;
	m_fBlendTimeAuto			= 2.7f;
	m_fTimeBetweenPresets		= 16.0f;
	m_fTimeBetweenPresetsRand	= 10.0f;
	m_bSequentialPresetOrder    = false;
	m_bHardCutsDisabled			= true;
	m_fHardCutLoudnessThresh	= 2.5f;
	m_fHardCutHalflife			= 60.0f;
	m_fHardCutThresh			= m_fHardCutLoudnessThresh*2.0f;
    m_nCanvasStretch    = 100;
	m_nTexSizeX			= -1;	// -1 means "auto"
	m_nTexSizeY			= -1;	// -1 means "auto"
	m_nTexBitsPerCh     =  8;
	m_nGridX			= 64;//32;
	m_nGridY			= 64;//24;
	m_bEnableRating			= true;
    m_nFramesSinceResize = 0;
    // MilkDrop3 asks for ps_3_0 here but wrote it as 3, which the MD2_PS_ numbering reads as ps_2_x
    // and so leaves out every ps_3_0 preset
    m_nMaxPSVersion_ConfigPanel = MD2_PS_3_0;  // -1 = auto, 0 = disable shaders, otherwise an MD2_PS_ value
    m_nMaxPSVersion_DX9 = MD2_PS_3_0;
    m_nMaxPSVersion = MD2_PS_3_0;              // this one will be the ~min of the other two.
    m_nMaxImages = 3000;
    m_nMaxBytes  = 2000000000;

    m_bWarpShaderLock = false;
    m_bCompShaderLock = false;
    m_bNeedRescanTexturesDir = true;

    // RUNTIME SETTINGS THAT WE'VE ADDED
    m_prev_time = 0;
	m_bTexSizeWasAutoPow2	= (m_nTexSizeX == -2);
	m_bTexSizeWasAutoExact	= (m_nTexSizeX == -1);
	m_bPresetLockedByUser = false;
	m_bPresetLockedByCode = false;
	m_fStartTime	= 0.0f;
	m_fPresetStartTime = 0.0f;
	m_fNextPresetTime  = -1.0f;	// negative value means no time set (...it will be auto-set on first call to UpdateTime)
    m_nLoadingPreset   = 0;
    m_fLoadingPresetBlendTime = 0;
    m_nPresetsLoadedTotal = 0;
    m_fSnapPoint = 0.5f;
	m_pState    = &m_state_DO_NOT_USE[0];
	m_pOldState = &m_state_DO_NOT_USE[1];
	m_pNewState = &m_state_DO_NOT_USE[2];
    m_rand_frame = XMFLOAT4(0, 0, 0, 0);

	m_nPresets		= 0;
	m_nDirs			= 0;
    m_nPresetListCurPos = 0;
	m_nCurrentPreset = -1;
	m_szCurrentPresetFile[0] = 0;
    m_szLoadingPreset[0] = 0;
    m_bPresetListReady = false;
    m_szUpdatePresetMask[0] = 0;

    myfft.Init(576, MY_FFT_SAMPLES, -1);
	memset(&mysound, 0, sizeof(mysound));

    m_presetHistoryPos = 0;
    m_presetHistoryBackFence = 0;
    m_presetHistoryFwdFence = 0;

	m_lpVS[0]				= NULL;
	m_lpVS[1]				= NULL;
    #if (NUM_BLUR_TEX>0)
        for (int i=0; i<NUM_BLUR_TEX; i++)
        {
            m_lpBlur[i] = NULL;
            m_nBlurTexW[i] = 1;
            m_nBlurTexH[i] = 1;
        }
    #endif
    m_nHighestBlurTexUsedThisFrame = 0;
	m_verts					= NULL;
	m_verts_temp            = NULL;
	m_vertinfo				= NULL;
	m_indices_list			= NULL;
	m_indices_strip			= NULL;

    for (int i=0; i<4; i++)
        m_fRandStart[i] = 0;

    m_szPresetDir[0] = 0;
    m_szTexturesDir[0] = 0;
    m_szShaderIncludeText[0] = 0;
    m_nShaderIncludeTextLen = 0;
}

bool CPlugin::Open(ID3D11Device* device, const wchar_t* szPresetDir, const wchar_t* szTexturesDir, std::wstring& error)
{
    std::string device_error;
    m_lpDX = dx_device::create(device, device_error);
    if (!m_lpDX)
    {
        error = tegu::from_utf8(device_error);
        return false;
    }

    // The presets play in a different order each time
    srand(GetTickCount());

    SetPresetDir(szPresetDir);
    swprintf(m_szTexturesDir, MAX_PATH, L"%s", szTexturesDir);
    size_t len = wcslen(m_szTexturesDir);
    if (len > 0 && len < MAX_PATH-1 && m_szTexturesDir[len-1] != L'\\')
        lstrcatW(m_szTexturesDir, L"\\");

    if (!AllocateMyNonDx9Stuff())
    {
        error = L"MilkDrop's shaders can't be read";
        return false;
    }
    return true;
}

void CPlugin::SetPresetDir(const wchar_t* szPresetDir)
{
    wchar_t szNewDir[MAX_PATH];
    swprintf(szNewDir, MAX_PATH, L"%s", szPresetDir);
    size_t len = wcslen(szNewDir);
    if (len > 0 && len < MAX_PATH-1 && szNewDir[len-1] != L'\\')
        lstrcatW(szNewDir, L"\\");
    if (!wcscmp(szNewDir, m_szPresetDir))
        return;

    EnterCriticalSection(&g_cs);
    lstrcpyW(m_szPresetDir, szNewDir);
    LeaveCriticalSection(&g_cs);

    // A folder change after the first frame lists the new folder and moves on to one of its presets
    if (m_bInitialPresetSelected)
    {
        UpdatePresetList(false, true, false);
        LoadRandomPreset(m_fBlendTimeUser);
    }
}

bool CPlugin::Render(ID3D11Texture2D* target, double time, const float* pWaveL, const float* pWaveR)
{
    dx_texture* back_buffer = dx_texture::wrap_target(GetDevice()->d3d11(), target);
    if (!back_buffer)
        return false;

    // The first picture makes everything, and a new size remakes what follows the size
    bool resized = (int)back_buffer->width() != m_width || (int)back_buffer->height() != m_height;
    if (resized)
    {
        bool first = m_width == 0;
        m_width = (int)back_buffer->width();
        m_height = (int)back_buffer->height();
        if (!(first ? AllocateMyDX9Stuff() : ResizeCanvas()))
        {
            back_buffer->Release();
            return false;
        }
    }

    DoTime(time);
    AnalyzeNewSound(pWaveL, pWaveR);
    AlignWaves();

    GetDevice()->SetRenderTarget(0, back_buffer);
    back_buffer->Release();
    MyRenderFn(0);
    GetDevice()->SetRenderTarget(0, NULL);

    m_frame++;
    return true;
}



void ConvertLLCto1310(char* d, const char *s)
{
    // src and dest can NOT be the same pointer.
    assert(s != d);

    while (*s)
    {
        if (*s == LINEFEED_CONTROL_CHAR)
        {
            *d++ = 13;
            *d++ = 10;
        }
        else
        {
            *d++ = *s;
        }
        s++;
    };
    *d = 0;
}

void StripComments(char* str)
{
    if (!str || !str[0] || !str[1])
        return;

    char c0 = str[0];
    char c1 = str[1];
    char* dest = str;
    char* p = &str[1];
    bool bIgnoreTilEndOfLine = false;
    bool bIgnoreTilCloseComment = false; //this one takes precedence
    int nCharsToSkip = 0;
    while (1)
    {
        // handle '//' comments
        if (!bIgnoreTilCloseComment && c0=='/' && c1=='/')
            bIgnoreTilEndOfLine = true;
        if (bIgnoreTilEndOfLine && (c0==10 || c0==13))
        {
            bIgnoreTilEndOfLine = false;
            nCharsToSkip = 0;
        }

        // handle /* */ comments
        if (!bIgnoreTilEndOfLine && c0=='/' && c1=='*')
            bIgnoreTilCloseComment = true;
        if (bIgnoreTilCloseComment && c0=='*' && c1=='/')
        {
            bIgnoreTilCloseComment = false;
            nCharsToSkip = 2;
        }

        if (!bIgnoreTilEndOfLine && !bIgnoreTilCloseComment)
        {
            if (nCharsToSkip > 0)
                nCharsToSkip--;
            else
                *dest++ = c0;
        }

        if (c1==0)
            break;

        p++;
        c0 = c1;
        c1 = *p;
    }

    *dest++ = 0;
}

int CPlugin::AllocateMyNonDx9Stuff()
{
    // This gets called only once, when your plugin is actually launched.
    // If only the config panel is launched, this does NOT get called.
    //   (whereas MyPreInitialize() still does).
    // If anything fails here, return FALSE to safely exit the plugin,
    //   but only after displaying a messagebox giving the user some information
    //   about what went wrong.

    g_hThread = INVALID_HANDLE_VALUE;
    g_bThreadAlive = false;
    g_bThreadShouldQuit = false;

    // read in 'm_szShaderIncludeText'
    ReadDataToString(milkdrop3::include_fx(), m_szShaderIncludeText, sizeof(m_szShaderIncludeText)-4, false);
	StripComments(m_szShaderIncludeText);
	m_nShaderIncludeTextLen = lstrlenA(m_szShaderIncludeText);
    ReadDataToString(milkdrop3::warp_vs_fx(), m_szDefaultWarpVShaderText, sizeof(m_szDefaultWarpVShaderText), true);
    ReadDataToString(milkdrop3::warp_ps_fx(), m_szDefaultWarpPShaderText, sizeof(m_szDefaultWarpPShaderText), true);
    ReadDataToString(milkdrop3::comp_vs_fx(), m_szDefaultCompVShaderText, sizeof(m_szDefaultCompVShaderText), true);
    ReadDataToString(milkdrop3::comp_ps_fx(), m_szDefaultCompPShaderText, sizeof(m_szDefaultCompPShaderText), true);
    ReadDataToString(milkdrop3::blur_vs_fx(), m_szBlurVS, sizeof(m_szBlurVS), true);
    ReadDataToString(milkdrop3::blur1_ps_fx(), m_szBlurPSX, sizeof(m_szBlurPSX), true);
    ReadDataToString(milkdrop3::blur2_ps_fx(), m_szBlurPSY, sizeof(m_szBlurPSY), true);

	m_pState->Default();
	m_pOldState->Default();
    m_pNewState->Default();

	//LoadRandomPreset(0.0f);   -avoid this here; causes some DX9 stuff to happen.

    return true;
}

//----------------------------------------------------------------------

void CancelThread(int max_wait_time_ms)
{
    g_bThreadShouldQuit = true;
    int waited = 0;
    while (g_bThreadAlive && waited < max_wait_time_ms)
    {
        Sleep(30);
        waited += 30;
    }

    if (g_bThreadAlive)
    {
        TerminateThread(g_hThread,0);
        g_bThreadAlive = false;
    }

    if (g_hThread != INVALID_HANDLE_VALUE)
        CloseHandle(g_hThread);
    g_hThread = INVALID_HANDLE_VALUE;
}

void CPlugin::CleanUpMyNonDx9Stuff()
{
    // This gets called only once, when your plugin exits.
    // Be sure to clean up any objects here that were
    //   created/initialized in AllocateMyNonDx9Stuff.

    // The preset scan reads the presets of this CPlugin, so it can't outlive it
    CancelThread(3000);
}

float SquishToCenter(float x, float fExp)
{
    if (x > 0.5f)
        return powf(x*2-1, fExp)*0.5f + 0.5f;

    return (1-powf(1-x*2, fExp))*0.5f;
}

int GetNearestPow2Size(int w, int h)
{
	float fExp = logf( max(w,h)*0.75f + 0.25f*min(w,h) ) / logf(2.0f);
    float bias = 0.55f;
    if (fExp + bias >= 11.0f)   // ..don't jump to 2048x2048 quite as readily
        bias = 0.5f;
	int   nExp = (int)(fExp + bias);
	int log2size = (int)powf(2.0f, (float)nExp);
    return log2size;
}

int CPlugin::AllocateMyDX9Stuff()
{
    // Called when the plugin draws its first picture. A later size change calls ResizeCanvas.

    m_nFramesSinceResize = 0;


    // Shader model 4 runs every shader a Direct3D 9 card could
    m_nMaxPSVersion_DX9 = MD2_PS_3_0;
    if (m_nMaxPSVersion_ConfigPanel == -1)
        m_nMaxPSVersion = m_nMaxPSVersion_DX9;
    else
        m_nMaxPSVersion = m_nMaxPSVersion_ConfigPanel;

    // SHADERS
    //-------------------------------------
    if (m_nMaxPSVersion > MD2_PS_NONE)
    {
        // Load the FALLBACK shaders, then the BLUR shaders
        if (!RecompilePShader(m_szDefaultWarpPShaderText, &m_fallbackShaders_ps.warp, SHADER_WARP, true, 2) ||
            !RecompileVShader(m_szDefaultWarpVShaderText, &m_fallbackShaders_vs.warp, SHADER_WARP, true) ||
            !RecompileVShader(m_szDefaultCompVShaderText, &m_fallbackShaders_vs.comp, SHADER_COMP, true) ||
            !RecompilePShader(m_szDefaultCompPShaderText, &m_fallbackShaders_ps.comp, SHADER_COMP, true, 2) ||
            !RecompileVShader(m_szBlurVS, &m_BlurShaders[0].vs, SHADER_BLUR, true) ||
            !RecompilePShader(m_szBlurPSX, &m_BlurShaders[0].ps, SHADER_BLUR, true, 2) ||
            !RecompileVShader(m_szBlurVS, &m_BlurShaders[1].vs, SHADER_BLUR, true) ||
            !RecompilePShader(m_szBlurPSY, &m_BlurShaders[1].ps, SHADER_BLUR, true, 2))
        {
            dumpmsg(L"MilkDrop's built-in shaders don't compile");
            return false;
        }
    }

    if (!MakeCanvas())
        return false;

    // BUILD VERTEX LIST for final composite blit.
    BuildCompositeGrid();

    // -----------------

	//dumpmsg("Init: mesh allocation");
	m_verts      = new MYVERTEX[(m_nGridX+1)*(m_nGridY+1)];
	m_verts_temp = new MYVERTEX[(m_nGridX+2) * 4];
	m_vertinfo   = new td_vertinfo[(m_nGridX+1)*(m_nGridY+1)];
	m_indices_strip = new int[(m_nGridX+2)*(m_nGridY*2)];
	m_indices_list  = new int[m_nGridX*m_nGridY*6];

	ComputeMeshGeometry();
	for (int nVert=0; nVert<(m_nGridX+1)*(m_nGridY+1); nVert++)
	{
        m_vertinfo[nVert].a = 1;
        m_vertinfo[nVert].c = 0;
	}
    BuildMeshIndices();

    // GENERATED TEXTURES FOR SHADERS
    //-------------------------------------
    if (m_nMaxPSVersion > 0)
    {
        // Generate noise textures
        if (!AddNoiseTex(L"noise_lq",      256, 1)) return false;
        if (!AddNoiseTex(L"noise_lq_lite",  32, 1)) return false;
        if (!AddNoiseTex(L"noise_mq",      256, 4)) return false;
        if (!AddNoiseTex(L"noise_hq",      256, 8)) return false;

        if (!AddNoiseVol(L"noisevol_lq", 32, 1)) return false;
        if (!AddNoiseVol(L"noisevol_hq", 32, 4)) return false;
    }

    if (!m_bInitialPresetSelected)
    {
		UpdatePresetList(true); //...just does its initial burst!
        LoadRandomPreset(0.0f);
        m_bInitialPresetSelected = true;
    }
    else
        LoadShaders(&m_shaders, m_pState);  // Also force-load the shaders - otherwise they'd only get compiled on a preset switch.

	return true;
}

bool CPlugin::ResizeCanvas()
{
    // Only the canvas, the blur textures and the mesh's aspect follow the size. The textures keep
    // their objects, so the shaders that bound them by name keep them.
    m_nFramesSinceResize = 0;
    if (!MakeCanvas())
        return false;
    ComputeMeshGeometry();
    return true;
}

bool CPlugin::MakeCanvas()
{
    // Makes the canvas and blur textures at the size the picture needs, or gives the ones there are
    // that size
    int nNewCanvasStretch = (m_nCanvasStretch == 0) ? 100 : m_nCanvasStretch;
    {
        int log2texsize = GetNearestPow2Size(GetWidth(), GetHeight());

        // auto-guess texsize
	    if (m_bTexSizeWasAutoExact)
		{
			m_nTexSizeX = GetWidth();
			m_nTexSizeY = GetHeight();
		}
        else if (m_bTexSizeWasAutoPow2)
	    {
		    m_nTexSizeX = log2texsize;
			m_nTexSizeY = log2texsize;
	    }

	    // clip texsize by the largest texture of feature level 10
	    if (m_nTexSizeX > D3D10_REQ_TEXTURE2D_U_OR_V_DIMENSION)
		    m_nTexSizeX = D3D10_REQ_TEXTURE2D_U_OR_V_DIMENSION;
	    if (m_nTexSizeY > D3D10_REQ_TEXTURE2D_U_OR_V_DIMENSION)
		    m_nTexSizeY = D3D10_REQ_TEXTURE2D_U_OR_V_DIMENSION;

        // apply canvas stretch
        m_nTexSizeX = (m_nTexSizeX * 100)/nNewCanvasStretch;
        m_nTexSizeY = (m_nTexSizeY * 100)/nNewCanvasStretch;

        // re-compute closest power-of-2 size, now that we've factored in the stretching...
        log2texsize = GetNearestPow2Size(m_nTexSizeX, m_nTexSizeY);
        if (m_bTexSizeWasAutoPow2)
	    {
		    m_nTexSizeX = log2texsize;
			m_nTexSizeY = log2texsize;
	    }

        // snap to 16x16 blocks
        m_nTexSizeX = ((m_nTexSizeX+15)/16)*16;
        m_nTexSizeY = ((m_nTexSizeY+15)/16)*16;

		// determine format for VS1/VS2.  Without an alpha channel, shaders read an alpha of 1, as
		// they did from Direct3D 9's X8R8G8B8 canvas.
		DXGI_FORMAT fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
		UINT support = 0;
		if (m_nTexBitsPerCh == 8 &&
			SUCCEEDED(GetDevice()->d3d11()->CheckFormatSupport(DXGI_FORMAT_B8G8R8X8_UNORM, &support)) &&
			(support & D3D11_FORMAT_SUPPORT_RENDER_TARGET) && (support & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE))
			fmt = DXGI_FORMAT_B8G8R8X8_UNORM;
		else if (m_nTexBitsPerCh == 16)
			fmt = DXGI_FORMAT_R16G16B16A16_FLOAT;
		else if (m_nTexBitsPerCh == 32)
			fmt = DXGI_FORMAT_R32G32B32A32_FLOAT;

	    // A texture there is already gets the new size, and a missing one is made
	    auto make_target = [&](dx_texture*& t, int w, int h) {
	        if (t)
	            return t->resize_target(GetDevice()->d3d11(), w, h);
	        t = dx_texture::create_target(GetDevice()->d3d11(), w, h, fmt);
	        return t != NULL;
	    };

	    // reallocate
	    bool bSuccess = false;
	    do
	    {
		    // create VS1 and VS2
			bSuccess = make_target(m_lpVS[0], m_nTexSizeX, m_nTexSizeY) && make_target(m_lpVS[1], m_nTexSizeX, m_nTexSizeY);

			if (!bSuccess)
			{
                if (m_nTexSizeX > 256 || m_nTexSizeY > 256)
                {
                    m_nTexSizeX /= 2;
                    m_nTexSizeY /= 2;
                    m_nTexSizeX = ((m_nTexSizeX+15)/16)*16;
                    m_nTexSizeY = ((m_nTexSizeY+15)/16)*16;
                }
                else
                    break;
			}
	    }
	    while (!bSuccess);

	    if (!bSuccess)
	    {
		    dumpmsg(L"couldn't create the internal canvas textures - not enough video memory");
		    return false;
	    }

        // create blur textures w/same format.  A complete mip chain costs 33% more video mem then 1 full-sized VS.
        #if (NUM_BLUR_TEX>0)
            int w = m_nTexSizeX;
            int h = m_nTexSizeY;
            for (int i=0; i<NUM_BLUR_TEX; i++)
            {
                // main VS = 1024
                // blur0 = 512
                // blur1 = 256  <-  user sees this as "blur1"
                // blur2 = 128
                // blur3 = 128  <-  user sees this as "blur2"
                // blur4 =  64
                // blur5 =  64  <-  user sees this as "blur3"
                if (!(i&1) || (i<2))
                {
                    w = max(16, w/2);
                    h = max(16, h/2);
                }
                int w2 = ((w+3)/16)*16;
                int h2 = ((h+3)/4)*4;
                bool bExisted = m_lpBlur[i] != NULL;
                bool bMade = make_target(m_lpBlur[i], w2, h2);
                m_nBlurTexW[i] = w2;
                m_nBlurTexH[i] = h2;
                if (!bMade)
                {
                    m_nBlurTexW[i] = 1;
                    m_nBlurTexH[i] = 1;
                    dumpmsg(L"error creating blur textures");
                    break;
                }

                // add a new one to m_textures[], or give the entry there is its new size
                if (bExisted)
                {
                    for (TexInfo& t : m_textures)
                    {
                        if (t.texptr == m_lpBlur[i])
                        {
                            t.w = w2;
                            t.h = h2;
                        }
                    }
                    continue;
                }
                TexInfo x;
				swprintf(x.texname, 256, L"blur%d%s", i/2+1, (i%2) ? L"" : L"doNOTuseME");
                x.texptr  = m_lpBlur[i];
                x.w = w2;
                x.h = h2;
                x.d = 1;
                x.bEvictable    = false;
                x.nAge          = m_nPresetsLoadedTotal;
                x.nSizeInBytes  = 0;
                m_textures.push_back(x);
            }
        #endif
    }

    m_fAspectX = (m_nTexSizeY > m_nTexSizeX) ? m_nTexSizeX/(float)m_nTexSizeY : 1.0f;
    m_fAspectY = (m_nTexSizeX > m_nTexSizeY) ? m_nTexSizeY/(float)m_nTexSizeX : 1.0f;
    m_fInvAspectX = 1.0f/m_fAspectX;
    m_fInvAspectY = 1.0f/m_fAspectY;
    return true;
}

void CPlugin::BuildCompositeGrid()
{
	//   Direct3D 9 needed the vertices moved by half a pixel to sample at pixel centers, which
	//   Direct3D 11 does by itself.
	ZeroMemory(m_comp_verts, sizeof(MYVERTEX)*FCGSX*FCGSY);
    float fDivX = 1.0f / (float)(FCGSX-2);
    float fDivY = 1.0f / (float)(FCGSY-2);
    for (int j=0; j<FCGSY; j++)
    {
        int j2 = j - j/(FCGSY/2);
        float v = j2*fDivY;
        v = SquishToCenter(v, 3.0f);
        float sy = -(v*2-1);
        for (int i=0; i<FCGSX; i++)
        {
            int i2 = i - i/(FCGSX/2);
            float u = i2*fDivX;
            u = SquishToCenter(u, 3.0f);
            float sx = u*2-1;
            MYVERTEX* p = &m_comp_verts[i + j*FCGSX];
            p->x = sx;
            p->y = sy;
            p->z = 0;
            float rad, ang;
            UvToMathSpace( u, v, &rad, &ang );
                // fix-ups:
               if (i==FCGSX/2-1) {
                   if (j < FCGSY/2-1)
                       ang = 3.1415926535898f*1.5f;
                   else if (j == FCGSY/2-1)
                       ang = 3.1415926535898f*1.25f;
                   else if (j == FCGSY/2)
                       ang = 3.1415926535898f*0.75f;
                   else
                       ang = 3.1415926535898f*0.5f;
               }
               else if (i==FCGSX/2) {
                   if (j < FCGSY/2-1)
                       ang = 3.1415926535898f*1.5f;
                   else if (j == FCGSY/2-1)
                       ang = 3.1415926535898f*1.75f;
                   else if (j == FCGSY/2)
                       ang = 3.1415926535898f*0.25f;
                   else
                       ang = 3.1415926535898f*0.5f;
               }
               else if (j==FCGSY/2-1) {
                   if (i < FCGSX/2-1)
                       ang = 3.1415926535898f*1.0f;
                   else if (i == FCGSX/2-1)
                       ang = 3.1415926535898f*1.25f;
                   else if (i == FCGSX/2)
                       ang = 3.1415926535898f*1.75f;
                   else
                       ang = 3.1415926535898f*2.0f;
               }
               else if (j==FCGSY/2) {
                   if (i < FCGSX/2-1)
                       ang = 3.1415926535898f*1.0f;
                   else if (i == FCGSX/2-1)
                       ang = 3.1415926535898f*0.75f;
                   else if (i == FCGSX/2)
                       ang = 3.1415926535898f*0.25f;
                   else
                       ang = 3.1415926535898f*0.0f;
               }
            p->tu = u;
            p->tv = v;
            p->rad = rad;
            p->ang = ang;
            p->Diffuse = 0xFFFFFFFF;
        }
    }

    // build index list for final composite blit -
    // order should be friendly for interpolation of 'ang' value!
    int* cur_index = &m_comp_indices[0];
    for (int y=0; y<FCGSY-1; y++)
    {
        if (y==FCGSY/2-1)
            continue;
        for (int x=0; x<FCGSX-1; x++)
        {
            if (x==FCGSX/2-1)
                continue;
            bool left_half = (x < FCGSX/2);
            bool top_half  = (y < FCGSY/2);
            bool center_4 = ((x==FCGSX/2 || x==FCGSX/2-1) && (y==FCGSY/2 || y==FCGSY/2-1));

            if ( ((int)left_half + (int)top_half + (int)center_4) % 2 )
            {
                *(cur_index+0) = (y  )*FCGSX + (x  );
                *(cur_index+1) = (y  )*FCGSX + (x+1);
                *(cur_index+2) = (y+1)*FCGSX + (x+1);
                *(cur_index+3) = (y+1)*FCGSX + (x+1);
                *(cur_index+4) = (y+1)*FCGSX + (x  );
                *(cur_index+5) = (y  )*FCGSX + (x  );
            }
            else
            {
                *(cur_index+0) = (y+1)*FCGSX + (x  );
                *(cur_index+1) = (y  )*FCGSX + (x  );
                *(cur_index+2) = (y  )*FCGSX + (x+1);
                *(cur_index+3) = (y  )*FCGSX + (x+1);
                *(cur_index+4) = (y+1)*FCGSX + (x+1);
                *(cur_index+5) = (y+1)*FCGSX + (x  );
            }
            cur_index += 6;
        }
    }
}

void CPlugin::ComputeMeshGeometry()
{
	int nVert = 0;
	for (int y=0; y<=m_nGridY; y++)
	{
		for (int x=0; x<=m_nGridX; x++)
		{
			// precompute x,y,z
			m_verts[nVert].x = x/(float)m_nGridX*2.0f - 1.0f;
			m_verts[nVert].y = y/(float)m_nGridY*2.0f - 1.0f;
			m_verts[nVert].z = 0.0f;

			// precompute rad, ang, being conscious of aspect ratio
			m_vertinfo[nVert].rad = sqrtf(m_verts[nVert].x*m_verts[nVert].x*m_fAspectX*m_fAspectX + m_verts[nVert].y*m_verts[nVert].y*m_fAspectY*m_fAspectY);
			if (y==m_nGridY/2 && x==m_nGridX/2)
				m_vertinfo[nVert].ang = 0.0f;
			else
				m_vertinfo[nVert].ang = atan2f(m_verts[nVert].y*m_fAspectY, m_verts[nVert].x*m_fAspectX);

            m_verts[nVert].rad = m_vertinfo[nVert].rad;
            m_verts[nVert].ang = m_vertinfo[nVert].ang;
            m_verts[nVert].tu_orig =  m_verts[nVert].x*0.5f + 0.5f;
            m_verts[nVert].tv_orig = -m_verts[nVert].y*0.5f + 0.5f;

			nVert++;
		}
	}
}

void CPlugin::BuildMeshIndices()
{
    // generate triangle strips for the 4 quadrants.
    // each quadrant has m_nGridY/2 strips.
    // each strip has m_nGridX+2 *points* in it, or m_nGridX/2 polygons.
	int xref, yref;
	int nVert_strip = 0;
	for (int quadrant=0; quadrant<4; quadrant++)
	{
		for (int slice=0; slice < m_nGridY/2; slice++)
		{
			for (int i=0; i < m_nGridX + 2; i++)
			{
				// quadrants:	2 3
				//				0 1
				xref = i/2;
				yref = (i%2) + slice;

				if (quadrant & 1)
					xref = m_nGridX - xref;
				if (quadrant & 2)
					yref = m_nGridY - yref;

                int v = xref + (yref)*(m_nGridX+1);

				m_indices_strip[nVert_strip++] = v;
			}
		}
	}

    // also generate triangle lists for drawing the main warp mesh.
    int nVert_list = 0;
	for (int quadrant=0; quadrant<4; quadrant++)
	{
		for (int slice=0; slice < m_nGridY/2; slice++)
		{
			for (int i=0; i < m_nGridX/2; i++)
			{
				// quadrants:	2 3
				//				0 1
				xref = i;
				yref = slice;

				if (quadrant & 1)
					xref = m_nGridX-1 - xref;
				if (quadrant & 2)
					yref = m_nGridY-1 - yref;

                int v = xref + (yref)*(m_nGridX+1);

                m_indices_list[nVert_list++] = v;
                m_indices_list[nVert_list++] = v           +1;
                m_indices_list[nVert_list++] = v+m_nGridX+1  ;
                m_indices_list[nVert_list++] = v           +1;
                m_indices_list[nVert_list++] = v+m_nGridX+1  ;
                m_indices_list[nVert_list++] = v+m_nGridX+1+1;
			}
		}
	}
}


float fCubicInterpolate(float y0, float y1, float y2, float y3, float t)
{
   float a0,a1,a2,a3,t2;

   t2 = t*t;
   a0 = y3 - y2 - y0 + y1;
   a1 = y0 - y1 - a0;
   a2 = y2 - y0;
   a3 = y1;

   return(a0*t*t2+a1*t2+a2*t+a3);
}

DWORD dwCubicInterpolate(DWORD y0, DWORD y1, DWORD y2, DWORD y3, float t)
{
    // performs cubic interpolation on a D3DCOLOR value.
    DWORD ret = 0;
    DWORD shift = 0;
    for (int i=0; i<4; i++)
    {
        float f = fCubicInterpolate(
            ((y0 >> shift) & 0xFF)/255.0f,
            ((y1 >> shift) & 0xFF)/255.0f,
            ((y2 >> shift) & 0xFF)/255.0f,
            ((y3 >> shift) & 0xFF)/255.0f,
            t
        );
        if (f<0)
            f = 0;
        if (f>1)
            f = 1;
        ret |= ((DWORD)(f*255)) << shift;
        shift += 8;
    }
    return ret;
}

bool CPlugin::AddNoiseTex(const wchar_t* szTexName, int size, int zoom_factor)
{
    // size = width & height of the texture;
    // zoom_factor = how zoomed-in the texture features should be.
    //           1 = random noise
    //           2 = smoothed (interp)
    //           4/8/16... = cubic interp.

    // Synthesize noise texture(s), as A8R8G8B8 pixels
    std::vector<DWORD> pixels((size_t)size*size);
    int dwords_per_line = size;

    // write to the bits...
    DWORD* dst = pixels.data();
    int RANGE = (zoom_factor > 1) ? 216 : 256;
    for (int y=0; y<size; y++) {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        srand(q.LowPart ^ q.HighPart ^ rand());
        for (int x=0; x<size; x++) {
            dst[x] = (((DWORD)(rand() % RANGE)+RANGE/2) << 24) |
                     (((DWORD)(rand() % RANGE)+RANGE/2) << 16) |
                     (((DWORD)(rand() % RANGE)+RANGE/2) <<  8) |
                     (((DWORD)(rand() % RANGE)+RANGE/2)      );
        }
        // swap some pixels randomly, to improve 'randomness'
        for (int x=0; x<size; x++)
        {
            int x1 = (rand() ^ q.LowPart ) % size;
            int x2 = (rand() ^ q.HighPart) % size;
            DWORD temp = dst[x2];
            dst[x2] = dst[x1];
            dst[x1] = temp;
        }
        dst += dwords_per_line;
    }

    // smoothing
    if (zoom_factor > 1)
    {
        // first go ACROSS, blending cubically on X, but only on the main lines.
        dst = pixels.data();
        for (int y=0; y<size; y+=zoom_factor)
            for (int x=0; x<size; x++)
                if (x % zoom_factor)
                {
                    int base_x = (x/zoom_factor)*zoom_factor + size;
                    int base_y = y*dwords_per_line;
                    DWORD y0 = dst[ base_y + ((base_x - zoom_factor  ) % size) ];
                    DWORD y1 = dst[ base_y + ((base_x                ) % size) ];
                    DWORD y2 = dst[ base_y + ((base_x + zoom_factor  ) % size) ];
                    DWORD y3 = dst[ base_y + ((base_x + zoom_factor*2) % size) ];

                    float t = (x % zoom_factor)/(float)zoom_factor;

                    DWORD result = dwCubicInterpolate(y0, y1, y2, y3, t);

                    dst[ y*dwords_per_line + x ] = result;
                }

        // next go down, doing cubic interp along Y, on every line.
        for (int x=0; x<size; x++)
            for (int y=0; y<size; y++)
                if (y % zoom_factor)
                {
                    int base_y = (y/zoom_factor)*zoom_factor + size;
                    DWORD y0 = dst[ ((base_y - zoom_factor  ) % size)*dwords_per_line + x ];
                    DWORD y1 = dst[ ((base_y                ) % size)*dwords_per_line + x ];
                    DWORD y2 = dst[ ((base_y + zoom_factor  ) % size)*dwords_per_line + x ];
                    DWORD y3 = dst[ ((base_y + zoom_factor*2) % size)*dwords_per_line + x ];

                    float t = (y % zoom_factor)/(float)zoom_factor;

                    DWORD result = dwCubicInterpolate(y0, y1, y2, y3, t);

                    dst[ y*dwords_per_line + x ] = result;
                }

    }

    // with mipmaps, as Direct3D 9 generated them
    dx_texture* pNoiseTex = dx_texture::create_2d(GetDevice()->d3d11(), GetDevice()->context(), size, size, (const uint32_t*)pixels.data(), true);
    if (!pNoiseTex)
    {
        dumpmsg(L"couldn't create noise texture");
        return false;
    }

    // add it to m_textures[].
    TexInfo x;
    lstrcpyW(x.texname, szTexName);
    x.texptr  = pNoiseTex;
    x.w = size;
    x.h = size;
    x.d = 1;
    x.bEvictable    = false;
    x.nAge          = m_nPresetsLoadedTotal;
    x.nSizeInBytes  = 0;
    m_textures.push_back(x);

    return true;
}

bool CPlugin::AddNoiseVol(const wchar_t* szTexName, int size, int zoom_factor)
{
    // size = width & height & depth of the texture;
    // zoom_factor = how zoomed-in the texture features should be.
    //           1 = random noise
    //           2 = smoothed (interp)
    //           4/8/16... = cubic interp.

    // Synthesize noise texture(s), as A8R8G8B8 pixels
    std::vector<DWORD> pixels((size_t)size*size*size);

    // write to the bits...
    int dwords_per_slice = size*size;
    int dwords_per_line = size;
    int RANGE = (zoom_factor > 1) ? 216 : 256;
    for (int z=0; z<size; z++) {
        DWORD* dst = pixels.data() + z*dwords_per_slice;
        for (int y=0; y<size; y++) {
            LARGE_INTEGER q;
            QueryPerformanceCounter(&q);
            srand(q.LowPart ^ q.HighPart ^ rand());
            for (int x=0; x<size; x++) {
                dst[x] = (((DWORD)(rand() % RANGE)+RANGE/2) << 24) |
                         (((DWORD)(rand() % RANGE)+RANGE/2) << 16) |
                         (((DWORD)(rand() % RANGE)+RANGE/2) <<  8) |
                         (((DWORD)(rand() % RANGE)+RANGE/2)      );
            }
            // swap some pixels randomly, to improve 'randomness'
            for (int x=0; x<size; x++)
            {
                int x1 = (rand() ^ q.LowPart ) % size;
                int x2 = (rand() ^ q.HighPart) % size;
                DWORD temp = dst[x2];
                dst[x2] = dst[x1];
                dst[x1] = temp;
            }
            dst += dwords_per_line;
        }
    }

    // smoothing
    if (zoom_factor > 1)
    {
        // first go ACROSS, blending cubically on X, but only on the main lines.
        DWORD* dst = pixels.data();
        for (int z=0; z<size; z+=zoom_factor)
            for (int y=0; y<size; y+=zoom_factor)
                for (int x=0; x<size; x++)
                    if (x % zoom_factor)
                    {
                        int base_x = (x/zoom_factor)*zoom_factor + size;
                        int base_y = z*dwords_per_slice + y*dwords_per_line;
                        DWORD y0 = dst[ base_y + ((base_x - zoom_factor  ) % size) ];
                        DWORD y1 = dst[ base_y + ((base_x                ) % size) ];
                        DWORD y2 = dst[ base_y + ((base_x + zoom_factor  ) % size) ];
                        DWORD y3 = dst[ base_y + ((base_x + zoom_factor*2) % size) ];

                        float t = (x % zoom_factor)/(float)zoom_factor;

                        DWORD result = dwCubicInterpolate(y0, y1, y2, y3, t);

                        dst[ z*dwords_per_slice + y*dwords_per_line + x ] = result;
                    }

        // next go down, doing cubic interp along Y, on the main slices.
        for (int z=0; z<size; z+=zoom_factor)
            for (int x=0; x<size; x++)
                for (int y=0; y<size; y++)
                    if (y % zoom_factor)
                    {
                        int base_y = (y/zoom_factor)*zoom_factor + size;
                        int base_z = z*dwords_per_slice;
                        DWORD y0 = dst[ ((base_y - zoom_factor  ) % size)*dwords_per_line + base_z + x ];
                        DWORD y1 = dst[ ((base_y                ) % size)*dwords_per_line + base_z + x ];
                        DWORD y2 = dst[ ((base_y + zoom_factor  ) % size)*dwords_per_line + base_z + x ];
                        DWORD y3 = dst[ ((base_y + zoom_factor*2) % size)*dwords_per_line + base_z + x ];

                        float t = (y % zoom_factor)/(float)zoom_factor;

                        DWORD result = dwCubicInterpolate(y0, y1, y2, y3, t);

                        dst[ y*dwords_per_line + base_z + x ] = result;
                    }

        // next go through, doing cubic interp along Z, everywhere.
        for (int x=0; x<size; x++)
            for (int y=0; y<size; y++)
                for (int z=0; z<size; z++)
                    if (z % zoom_factor)
                    {
                        int base_y = y*dwords_per_line;
                        int base_z = (z/zoom_factor)*zoom_factor + size;
                        DWORD y0 = dst[ ((base_z - zoom_factor  ) % size)*dwords_per_slice + base_y + x ];
                        DWORD y1 = dst[ ((base_z                ) % size)*dwords_per_slice + base_y + x ];
                        DWORD y2 = dst[ ((base_z + zoom_factor  ) % size)*dwords_per_slice + base_y + x ];
                        DWORD y3 = dst[ ((base_z + zoom_factor*2) % size)*dwords_per_slice + base_y + x ];

                        float t = (z % zoom_factor)/(float)zoom_factor;

                        DWORD result = dwCubicInterpolate(y0, y1, y2, y3, t);

                        dst[ z*dwords_per_slice + base_y + x ] = result;
                    }

    }

    dx_texture* pNoiseTex = dx_texture::create_3d(GetDevice()->d3d11(), size, size, size, (const uint32_t*)pixels.data());
    if (!pNoiseTex)
    {
        dumpmsg(L"couldn't create 3d noise texture");
        return false;
    }

    // add it to m_textures[].
    TexInfo x;
    lstrcpyW(x.texname, szTexName);
    x.texptr  = pNoiseTex;
    x.w = size;
    x.h = size;
    x.d = size;
    x.bEvictable    = false;
    x.nAge          = m_nPresetsLoadedTotal;
    x.nSizeInBytes  = 0;
    m_textures.push_back(x);

    return true;
}


void VShaderInfo::Clear()
{
    SafeRelease(ptr);
    SafeRelease(CT);
    params.Clear();
}
void PShaderInfo::Clear()
{
    SafeRelease(ptr);
    SafeRelease(CT);
    params.Clear();
}

// global_CShaderParams_master_list: a master list of all CShaderParams classes in existence.
//   ** when we evict a texture, we need to NULL out any texptrs these guys have! **
CShaderParamsList global_CShaderParams_master_list;
CShaderParams::CShaderParams() {
    global_CShaderParams_master_list.push_back(this);
}

CShaderParams::~CShaderParams() {
    auto first = global_CShaderParams_master_list.begin();

    int N = global_CShaderParams_master_list.size();
    for (int i=0; i<N; i++)
        if (global_CShaderParams_master_list[i] == this)
            global_CShaderParams_master_list.erase(first + i);
    texsize_params.clear();
}

void CShaderParams::OnTextureEvict(dx_texture* texptr)
{
    for (int i=0; i<sizeof(m_texture_bindings)/sizeof(m_texture_bindings[0]); i++)
        if (m_texture_bindings[i].texptr == texptr)
            m_texture_bindings[i].texptr = NULL;
}

void CShaderParams::Clear()
{
    // float4 handles:
    rand_frame  = NULL;
    rand_preset = NULL;

    ZeroMemory(rot_mat, sizeof(rot_mat));
    ZeroMemory(const_handles, sizeof(const_handles));
    ZeroMemory(q_const_handles, sizeof(q_const_handles));
    texsize_params.clear();

    // sampler stages for various PS texture bindings:
    for (int i=0; i<sizeof(m_texture_bindings)/sizeof(m_texture_bindings[0]); i++)
    {
        m_texture_bindings[i].texptr = NULL;
        m_texcode[i] = TEX_DISK;
    }
}

bool CPlugin::EvictSomeTexture()
{
    // note: this won't evict a texture whose age is zero,
    //       or whose reported size is zero!

    int N = (int)m_textures.size();
    int i;

    // find age gap
    int newest = 99999999;
    int oldest = 0;
    bool bAtLeastOneFound = false;
    for (i=0; i<N; i++)
        if (m_textures[i].bEvictable && m_textures[i].nSizeInBytes>0 && m_textures[i].nAge < m_nPresetsLoadedTotal-1) // note: -1 here keeps images around for the blend-from preset, too...
        {
            newest = min(newest, m_textures[i].nAge);
            oldest = max(oldest, m_textures[i].nAge);
            bAtLeastOneFound = true;
        }
    if (!bAtLeastOneFound)
        return false;

    // find the "biggest" texture, but dilate things so that the newest textures
    // are HALF as big as the oldest textures, and thus, less likely to get booted.
    int biggest_bytes = 0;
    int biggest_index = -1;
    for (i=0; i<N; i++)
        if (m_textures[i].bEvictable && m_textures[i].nSizeInBytes>0 && m_textures[i].nAge < m_nPresetsLoadedTotal-1) // note: -1 here keeps images around for the blend-from preset, too...
        {
            float size_mult = 1.0f + (m_textures[i].nAge - newest)/(float)(oldest-newest);
            int bytes = (int)(m_textures[i].nSizeInBytes * size_mult);
            if (bytes > biggest_bytes)
            {
                biggest_bytes = bytes;
                biggest_index = i;
            }
        }
    if (biggest_index == -1)
        return false;


    // evict that sucker
    assert(m_textures[biggest_index].texptr);

    // notify all CShaderParams classes that we're releasing a bindable texture!!
    N = (int)global_CShaderParams_master_list.size();
    for (i=0; i<N; i++)
        global_CShaderParams_master_list[i]->OnTextureEvict( m_textures[biggest_index].texptr );

    // 2. erase the texture itself
    SafeRelease(m_textures[biggest_index].texptr);
    m_textures.erase(m_textures.begin() + biggest_index);

    return true;
}

std::wstring texture_exts[] = { L"jpg", L"dds", L"png", L"tga", L"bmp", L"dib", };
const wchar_t szExtsWithSlashes[] = L"jpg|png|dds|etc.";
typedef std::vector<std::wstring> StringVec;
bool PickRandomTexture(const wchar_t* prefix, wchar_t* szRetTextureFilename)  //should be MAX_PATH chars
{
    static StringVec texfiles;
    static DWORD     texfiles_timestamp = 0;   // update this a max of every ~2 seconds or so

    // if it's been more than a few seconds since the last textures dir scan, redo it.
    // (..just enough to make sure we don't do it more than once per preset load)
    //DWORD t = timeGetTime(); // in milliseconds
    //if (abs(t - texfiles_timestamp) > 2000)
    if (g_plugin->m_bNeedRescanTexturesDir)
    {
        g_plugin->m_bNeedRescanTexturesDir = false;//texfiles_timestamp = t;
        texfiles.clear();

        wchar_t szMask[MAX_PATH];
        swprintf(szMask, MAX_PATH, L"%s*.*", g_plugin->m_szTexturesDir);

		WIN32_FIND_DATAW ffd = {0};

        HANDLE hFindFile = INVALID_HANDLE_VALUE;
	    if( (hFindFile = FindFirstFileW(szMask, &ffd )) == INVALID_HANDLE_VALUE )		// note: returns filename -without- path
            return false;

        // first, count valid texture files
        do
        {
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;

            wchar_t* ext = wcsrchr(ffd.cFileName, L'.');
            if (!ext)
                continue;

            for (size_t i=0; i<sizeof(texture_exts)/sizeof(texture_exts[0]); i++)
                if (!_wcsicmp(texture_exts[i].c_str(), ext+1))
                {
                    // valid texture found - add it to the list.  ("heart.jpg", for example)
                    texfiles.push_back( ffd.cFileName );
                    continue;
                }
        }
	    while (FindNextFileW(hFindFile, &ffd));
	    FindClose(hFindFile);
    }

    if (texfiles.size() == 0)
        return false;

    // then randomly pick one
    if (prefix==NULL || prefix[0]==0)
    {
        // pick randomly from entire list
        size_t i = rand() % texfiles.size();
        lstrcpyW(szRetTextureFilename, texfiles[i].c_str());
    }
    else
    {
        // only pick from files w/the right prefix
        StringVec temp_list;
        size_t N = texfiles.size();
        int len = lstrlenW(prefix);
        for (size_t i=0; i<N; i++)
            if (!_wcsnicmp(prefix, texfiles[i].c_str(), len))
                temp_list.push_back(texfiles[i]);
        N = temp_list.size();
        if (N==0)
            return false;
        // pick randomly from the subset
        size_t i = rand() % temp_list.size();
        lstrcpyW(szRetTextureFilename, temp_list[i].c_str());
    }
    return true;
}

void CShaderParams::CacheParams(dx_constant_table* pCT, bool bHardErrors)
{
    Clear();

    if (!pCT)
        return;

    #define MAX_RAND_TEX 16
    std::wstring RandTexName[MAX_RAND_TEX];

    // pass 1: find all the samplers (and texture bindings).
    for (const dx9on11::constant& constant : pCT->constants())
    {
        // constant.name  = sampler_main
        // constant.type  = sampler
        // constant.stage = 3
        const dx9on11::constant* const cd = &constant;
        if (cd->type == dx9on11::constant::kind::sampler && cd->stage < sizeof(m_texture_bindings)/sizeof(m_texture_bindings[0]))
        {
            const UINT RegisterIndex = cd->stage;
            assert(m_texture_bindings[RegisterIndex].texptr == NULL);

            // remove "sampler_" prefix to create root file name.  could still have "FW_" prefix or something like that.
            wchar_t szRootName[MAX_PATH];
            if (!strncmp(cd->name.c_str(), "sampler_", 8))
                lstrcpynW(szRootName, tegu::from_utf8(cd->name.substr(8)).c_str(), MAX_PATH);
            else
                lstrcpynW(szRootName, tegu::from_utf8(cd->name).c_str(), MAX_PATH);

            // also peel off "XY_" prefix, if it's there, to specify filtering & wrap mode.
            bool bBilinear = true;
            bool bWrap     = true;
            bool bWrapFilterSpecified = false;
            if (lstrlenW(szRootName) > 3 && szRootName[2]==L'_')
            {
                wchar_t temp[3];
                temp[0] = szRootName[0];
                temp[1] = szRootName[1];
                temp[2] = 0;
                // convert to uppercase
                if (temp[0] >= L'a' && temp[0] <= L'z')
                    temp[0] -= L'a' - L'A';
                if (temp[1] >= L'a' && temp[1] <= L'z')
                    temp[1] -= L'a' - L'A';

                if      (!wcscmp(temp, L"FW")) { bWrapFilterSpecified = true; bBilinear = true;  bWrap = true; }
                else if (!wcscmp(temp, L"FC")) { bWrapFilterSpecified = true; bBilinear = true;  bWrap = false; }
                else if (!wcscmp(temp, L"PW")) { bWrapFilterSpecified = true; bBilinear = false; bWrap = true; }
                else if (!wcscmp(temp, L"PC")) { bWrapFilterSpecified = true; bBilinear = false; bWrap = false; }
                // also allow reverses:
                else if (!wcscmp(temp, L"WF")) { bWrapFilterSpecified = true; bBilinear = true;  bWrap = true; }
                else if (!wcscmp(temp, L"CF")) { bWrapFilterSpecified = true; bBilinear = true;  bWrap = false; }
                else if (!wcscmp(temp, L"WP")) { bWrapFilterSpecified = true; bBilinear = false; bWrap = true; }
                else if (!wcscmp(temp, L"CP")) { bWrapFilterSpecified = true; bBilinear = false; bWrap = false; }

                // peel off the prefix
                int i = 0;
                while (szRootName[i+3])
                {
                    szRootName[i] = szRootName[i+3];
                    i++;
                }
                szRootName[i] = 0;
            }
            m_texture_bindings[ RegisterIndex ].bWrap     = bWrap;
            m_texture_bindings[ RegisterIndex ].bBilinear = bBilinear;

            // if <szFileName> is "main", map it to the VS...
            if (!wcscmp(L"main", szRootName))
            {
                m_texture_bindings[ RegisterIndex ].texptr    = NULL;
                m_texcode[ RegisterIndex ] = TEX_VS;
            }
            #if (NUM_BLUR_TEX >= 2)
            else if (!wcscmp(L"blur1", szRootName))
            {
                m_texture_bindings[ RegisterIndex ].texptr = g_plugin->m_lpBlur[1];
                m_texcode         [ RegisterIndex ]        = TEX_BLUR1;
                if (!bWrapFilterSpecified) { // when sampling blur textures, default is CLAMP
                    m_texture_bindings[ RegisterIndex ].bWrap = false;
                    m_texture_bindings[ RegisterIndex ].bBilinear = true;
                }
            }
            #endif
            #if (NUM_BLUR_TEX >= 4)
                else if (!wcscmp(L"blur2", szRootName))
                {
                    m_texture_bindings[ RegisterIndex ].texptr = g_plugin->m_lpBlur[3];
                    m_texcode         [ RegisterIndex ]        = TEX_BLUR2;
                    if (!bWrapFilterSpecified) { // when sampling blur textures, default is CLAMP
                        m_texture_bindings[ RegisterIndex ].bWrap = false;
                        m_texture_bindings[ RegisterIndex ].bBilinear = true;
                    }
                }
            #endif
            #if (NUM_BLUR_TEX >= 6)
                else if (!wcscmp(L"blur3", szRootName))
                {
                    m_texture_bindings[ RegisterIndex ].texptr    = g_plugin->m_lpBlur[5];
                    m_texcode         [ RegisterIndex ]        = TEX_BLUR3;
                    if (!bWrapFilterSpecified) { // when sampling blur textures, default is CLAMP
                        m_texture_bindings[ RegisterIndex ].bWrap = false;
                        m_texture_bindings[ RegisterIndex ].bBilinear = true;
                    }
                }
            #endif
            #if (NUM_BLUR_TEX >= 8)
                else if (!wcscmp("blur4", szRootName))
                {
                    m_texture_bindings[ RegisterIndex ].texptr    = g_plugin->m_lpBlur[7];
                    m_texcode         [ RegisterIndex ]        = TEX_BLUR4;
                    if (!bWrapFilterSpecified) { // when sampling blur textures, default is CLAMP
                        m_texture_bindings[ RegisterIndex ].bWrap = false;
                        m_texture_bindings[ RegisterIndex ].bBilinear = true;
                    }
                }
            #endif
            #if (NUM_BLUR_TEX >= 10)
                else if (!wcscmp("blur5", szRootName))
                {
                    m_texture_bindings[ RegisterIndex ].texptr    = g_plugin->m_lpBlur[9];
                    m_texcode         [ RegisterIndex ]        = TEX_BLUR5;
                    if (!bWrapFilterSpecified) { // when sampling blur textures, default is CLAMP
                        m_texture_bindings[ RegisterIndex ].bWrap = false;
                        m_texture_bindings[ RegisterIndex ].bBilinear = true;
                    }
                }
            #endif
            #if (NUM_BLUR_TEX >= 12)
                else if (!wcscmp("blur6", szRootName))
                {
                    m_texture_bindings[ RegisterIndex ].texptr    = g_plugin->m_lpBlur[11];
                    m_texcode         [ RegisterIndex ]        = TEX_BLUR6;
                    if (!bWrapFilterSpecified) { // when sampling blur textures, default is CLAMP
                        m_texture_bindings[ RegisterIndex ].bWrap = false;
                        m_texture_bindings[ RegisterIndex ].bBilinear = true;
                    }
                }
            #endif
            else
            {
                m_texcode[ RegisterIndex ] = TEX_DISK;

                // check for request for random texture.
                if (!wcsncmp(L"rand", szRootName, 4) &&
                    IsNumericChar(szRootName[4]) &&
                    IsNumericChar(szRootName[5]) &&
                    (szRootName[6]==0 || szRootName[6]=='_') )
                {
                    int rand_slot = -1;

                    // peel off filename prefix ("rand13_smalltiled", for example)
                    wchar_t prefix[MAX_PATH];
                    if (szRootName[6]==L'_')
                        lstrcpyW(prefix, &szRootName[7]);
                    else
                        prefix[0] = 0;
                    szRootName[6] = 0;

                    swscanf(&szRootName[4], L"%d", &rand_slot);
                    if (rand_slot >= 0 && rand_slot <= 15)      // otherwise, not a special filename - ignore it
                    {
                        if (!PickRandomTexture(prefix, szRootName))
                        {
                            if (prefix[0])
                                swprintf(szRootName, L"[rand%02d] %s*", rand_slot, prefix);
                            else
                                swprintf(szRootName, L"[rand%02d] *", rand_slot);
                        }
                        else
                        {
                            //chop off extension
                            wchar_t *p = wcsrchr(szRootName, L'.');
                            if (p)
                                *p = 0;
                        }

                        RandTexName[rand_slot] = szRootName; // we'll need to remember this for texsize_ params!
                    }
                }

                // see if <szRootName>.tga or .jpg has already been loaded.
                //   (if so, grab a pointer to it)
                //   (if NOT, create & load it).
                int N = g_plugin->m_textures.size();
                for (int n=0; n<N; n++) {
                    if (!wcscmp(g_plugin->m_textures[n].texname, szRootName))
                    {
                        // found a match - texture was already loaded
                        m_texture_bindings[ RegisterIndex ].texptr = g_plugin->m_textures[n].texptr;
                        // also bump its age down to zero! (for cache mgmt)
                        g_plugin->m_textures[n].nAge = g_plugin->m_nPresetsLoadedTotal;
                        break;
                    }
                }
                // if still not found, load it up / make a new texture
                if (!m_texture_bindings[ RegisterIndex ].texptr)
                {
                    TexInfo x;
                    wcsncpy(x.texname, szRootName, 254);
                    x.texptr  = NULL;
                    //x.texsize_param = NULL;

                    // check if we need to evict anything from the cache,
                    // due to our own cache constraints...
                    while (1)
                    {
                        int nTexturesCached = 0;
                        int nBytesCached = 0;
                        int N = g_plugin->m_textures.size();
                        for (int i=0; i<N; i++)
                            if (g_plugin->m_textures[i].bEvictable && g_plugin->m_textures[i].texptr)
                            {
                                nBytesCached += g_plugin->m_textures[i].nSizeInBytes;
                                nTexturesCached++;
                            }
                        if ( nTexturesCached < g_plugin->m_nMaxImages &&
                             nBytesCached < g_plugin->m_nMaxBytes )
                            break;
                        // otherwise, evict now - and loop until we are within the constraints
                        if (!g_plugin->EvictSomeTexture())
                            break; // or if there was nothing to evict, just give up
                    }

                    //load the texture
                    wchar_t szFilename[MAX_PATH];
                    for (size_t z=0; z<sizeof(texture_exts)/sizeof(texture_exts[0]) && !x.texptr; z++)
                    {
                        swprintf(szFilename, MAX_PATH, L"%s%s.%s", g_plugin->m_szTexturesDir, szRootName, texture_exts[z].c_str());
                        if (GetFileAttributesW(szFilename) == INVALID_FILE_ATTRIBUTES)
                        {
                            // try again, but in presets dir
                            swprintf(szFilename, MAX_PATH, L"%s%s.%s", g_plugin->m_szPresetDir, szRootName, texture_exts[z].c_str());
                            if (GetFileAttributesW(szFilename) == INVALID_FILE_ATTRIBUTES)
                              continue;
                        }

                        // The Windows Imaging Component reads the picture, at its own size
                        std::optional<std::vector<uint8_t>> bytes = tegu::read_file_bytes(szFilename);
                        tegu::pixel_image image = bytes ? tegu::decode_picture(*bytes, D3D10_REQ_TEXTURE2D_U_OR_V_DIMENSION) : tegu::pixel_image();
                        if (image.empty())
                            continue;

                        // keep trying to load it - if it fails due to memory, evict something and try again.
                        while (1)
                        {
                            x.texptr = dx_texture::create_2d(g_plugin->GetDevice()->d3d11(), g_plugin->GetDevice()->context(), image.width, image.height, image.pixels.data(), true);
                            if (!x.texptr && g_plugin->EvictSomeTexture())
                                continue;

                            if (x.texptr)
                            {
                                x.w = image.width;
                                x.h = image.height;
                                x.d = 1;
                                x.bEvictable    = true;
                                x.nAge          = g_plugin->m_nPresetsLoadedTotal;
                                int nPixels = image.width*image.height;
                                x.nSizeInBytes  =  nPixels*4 + 16384;  //plus some overhead
                            }
                            break;
                        }
                    }

                    if (!x.texptr)
                    {
		                wchar_t buf[2048];
                        swprintf(buf, 2048, L"Unable to load texture: %s.(%s)", szRootName, szExtsWithSlashes);
		                g_plugin->dumpmsg(buf);
                        g_plugin->AddError(buf, 6.0f, ERR_PRESET, true);
		                return;
                    }

                    g_plugin->m_textures.push_back(x);
                    m_texture_bindings[ RegisterIndex ].texptr    = x.texptr;
                }
            }
        }
    }

    // pass 2: bind all the float4's.  "texsize_XYZ" params will be filled out via knowledge of loaded texture sizes.
    for (const dx9on11::constant& constant : pCT->constants())
    {
        dx_constant_handle h = &constant;
        const dx9on11::constant* const cd = &constant;

        if (cd->type != dx9on11::constant::kind::sampler)
        {
            if (cd->type == dx9on11::constant::kind::matrix)
            {
                if      (!strcmp(cd->name.c_str(),"rot_s1" )) rot_mat[0]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_s2" )) rot_mat[1]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_s3" )) rot_mat[2]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_s4" )) rot_mat[3]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_d1" )) rot_mat[4]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_d2" )) rot_mat[5]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_d3" )) rot_mat[6]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_d4" )) rot_mat[7]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_f1" )) rot_mat[8]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_f2" )) rot_mat[9]  = h;
                else if (!strcmp(cd->name.c_str(),"rot_f3" )) rot_mat[10] = h;
                else if (!strcmp(cd->name.c_str(),"rot_f4" )) rot_mat[11] = h;
                else if (!strcmp(cd->name.c_str(),"rot_vf1")) rot_mat[12] = h;
                else if (!strcmp(cd->name.c_str(),"rot_vf2")) rot_mat[13] = h;
                else if (!strcmp(cd->name.c_str(),"rot_vf3")) rot_mat[14] = h;
                else if (!strcmp(cd->name.c_str(),"rot_vf4")) rot_mat[15] = h;
                else if (!strcmp(cd->name.c_str(),"rot_uf1")) rot_mat[16] = h;
                else if (!strcmp(cd->name.c_str(),"rot_uf2")) rot_mat[17] = h;
                else if (!strcmp(cd->name.c_str(),"rot_uf3")) rot_mat[18] = h;
                else if (!strcmp(cd->name.c_str(),"rot_uf4")) rot_mat[19] = h;
                else if (!strcmp(cd->name.c_str(),"rot_rand1")) rot_mat[20] = h;
                else if (!strcmp(cd->name.c_str(),"rot_rand2")) rot_mat[21] = h;
                else if (!strcmp(cd->name.c_str(),"rot_rand3")) rot_mat[22] = h;
                else if (!strcmp(cd->name.c_str(),"rot_rand4")) rot_mat[23] = h;
            }
            else
            {
                const char* Name = cd->name.c_str();
                if      (!strcmp(Name,"rand_frame"))  rand_frame  = h;
                else if (!strcmp(Name,"rand_preset")) rand_preset = h;
                else if (!strncmp(Name, "texsize_", 8))
                {
                    // remove "texsize_" prefix to find root file name.
                    wchar_t szRootName[MAX_PATH];
                    lstrcpynW(szRootName, tegu::from_utf8(&Name[8]).c_str(), MAX_PATH);

                    // check for request for random texture.
                    // it should be a previously-seen random index - just fetch/reuse the name.
                    if (!wcsncmp(L"rand", szRootName, 4) &&
                        IsNumericChar(szRootName[4]) &&
                        IsNumericChar(szRootName[5]) &&
                        (szRootName[6]==0 || szRootName[6]==L'_') )
                    {
                        int rand_slot = -1;

                        // ditch filename prefix ("rand13_smalltiled", for example)
                        // and just go by the slot
                        if (szRootName[6]==L'_')
                            szRootName[6] = 0;

                        swscanf(&szRootName[4], L"%d", &rand_slot);
                        if (rand_slot >= 0 && rand_slot <= 15)      // otherwise, not a special filename - ignore it
                            if (RandTexName[rand_slot].size() > 0)
                                lstrcpyW(szRootName, RandTexName[rand_slot].c_str());
                    }

                    // see if <szRootName>.tga or .jpg has already been loaded.
                    bool bTexFound = false;
                    size_t N = g_plugin->m_textures.size();
                    for (size_t n=0; n<N; n++) {
                        if (!wcscmp(g_plugin->m_textures[n].texname, szRootName))
                        {
                            // found a match - texture was loaded
                            TexSizeParamInfo y;
                            y.texname       = szRootName; //for debugging
                            y.texsize_param = h;
                            y.texptr        = g_plugin->m_textures[n].texptr;
                            texsize_params.push_back(y);

                            bTexFound = true;
                            break;
                        }
                    }

                    if (!bTexFound)
                    {
                        wchar_t buf[1024];
			            swprintf(buf, 1024, L"Unable to resolve texsize for a texture that is not in use! (%hs)", Name);
                        g_plugin->AddError(buf, 6.0f, ERR_PRESET, true);
                    }
                }
                else if (Name[0] == '_' && Name[1] == 'c')
                {
                    int z;
                    if (sscanf_s(&Name[2], "%d", &z)==1)
                        if (z >= 0 && z < (int)(sizeof(const_handles)/sizeof(const_handles[0])))
                            const_handles[z] = h;
                }
                else if (Name[0] == '_' && Name[1] == 'q')
                {
                    int z = Name[2] - 'a';
                    if (z >= 0 && z < (int)(sizeof(q_const_handles)/sizeof(q_const_handles[0])))
                        q_const_handles[z] = h;
                }
            }
        }
    }
}

//----------------------------------------------------------------------

bool CPlugin::RecompileVShader(const char* szShadersText, VShaderInfo *si, int shaderType, bool bHardErrors)
{
    si->Clear();

    // LOAD SHADER
    if (!LoadShaderFromMemory( szShadersText, "VS", "vs_1_1", &si->CT, &si->ptr, shaderType, bHardErrors))
        return false;

    // Track down texture & float4 param bindings for this shader.
    // Also loads any textures that need loaded.
    si->params.CacheParams(si->CT, bHardErrors);

    return true;
}

bool CPlugin::RecompilePShader(const char* szShadersText, PShaderInfo *si, int shaderType, bool bHardErrors, int PSVersion)
{
    assert(m_nMaxPSVersion > 0);

    si->Clear();

    // LOAD SHADER
    // Every version of the preset's shaders compiles for shader model 4, which runs all that
    // ps_2_0, ps_2_a, ps_2_b and ps_3_0 do.
    (void)PSVersion;
    if (!LoadShaderFromMemory( szShadersText, "PS", "ps_4_0", &si->CT, &si->ptr, shaderType, bHardErrors))
        return false;

    // Track down texture & float4 param bindings for this shader.
    // Also loads any textures that need loaded.
    si->params.CacheParams(si->CT, bHardErrors);

    return true;
}

void CPlugin::StartLoadingShaders(CState* pState)
{
    // A shader whose text can't be wrapped has no compile to wait for, and gets the fallback
    auto start = [&](PendingShader& pending, const char* szShaderText, int shaderType, int psVersion) {
        pending = PendingShader();
        pending.wanted = m_nMaxPSVersion > 0 && psVersion > 0;
        std::string text;
        if (pending.wanted && BuildShaderText(szShaderText, "PS", "ps_4_0", shaderType, text))
            pending.code = std::async(std::launch::async, [text = std::move(text)] { return dx_shader::compile_code(text, "PS", true); });
    };
    start(m_pendingShaders[0], pState->m_szWarpShadersText, SHADER_WARP, pState->m_nWarpPSVersion);
    start(m_pendingShaders[1], pState->m_szCompShadersText, SHADER_COMP, pState->m_nCompPSVersion);
}

bool CPlugin::ShadersLoaded() const
{
    for (const PendingShader& pending : m_pendingShaders)
    {
        if (pending.code.valid() && pending.code.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return false;
    }
    return true;
}

void CPlugin::FinishLoadingShaders(PShaderSet* sh)
{
    // Waits for the compiles that are still running. A shader that didn't compile gets the fallback.
    auto finish = [&](PendingShader& pending, PShaderInfo& si, const PShaderInfo& fallback, int shaderType) {
        si.Clear();
        if (!pending.wanted)
            return;
        dx9on11::compiled_code compiled = pending.code.valid() ? pending.code.get() : dx9on11::compiled_code{nullptr, "the shader can't be read"};
        pending = PendingShader();
        if (MakeShader(compiled, "ps_4_0", shaderType, &si.CT, &si.ptr))
        {
            si.params.CacheParams(si.CT, false);
            return;
        }
        fallback.ptr->AddRef();
        fallback.CT->AddRef();
        si.ptr = fallback.ptr;
        si.CT = fallback.CT;
        si.params = fallback.params;
    };
    finish(m_pendingShaders[0], sh->warp, m_fallbackShaders_ps.warp, SHADER_WARP);
    finish(m_pendingShaders[1], sh->comp, m_fallbackShaders_ps.comp, SHADER_COMP);
}

bool CPlugin::LoadShaders(PShaderSet* sh, CState* pState)
{
    StartLoadingShaders(pState);
    FinishLoadingShaders(sh);
    return true;
}


static const char* ShaderTypeName(int shaderType)
{
    switch (shaderType)
    {
    case SHADER_WARP:  return "warp";
    case SHADER_COMP:  return "composite";
    case SHADER_BLUR:  return "blur";
    case SHADER_OTHER: return "(other)";
    default:           return "(unknown)";
    }
}

bool CPlugin::LoadShaderFromMemory( const char* szOrigShaderText, const char* szFn, const char* szProfile,
                                    dx_constant_table** ppConstTable, dx_shader** ppShader, int shaderType, bool bHardErrors )
{
    (void)bHardErrors;
    *ppShader = NULL;
    *ppConstTable = NULL;
    std::string text;
    if (!BuildShaderText(szOrigShaderText, szFn, szProfile, shaderType, text))
        return false;
    return MakeShader(dx_shader::compile_code(text, szFn, szProfile[0] == 'p'), szProfile, shaderType, ppConstTable, ppShader);
}

bool CPlugin::MakeShader(const dx9on11::compiled_code& compiled, const char* szProfile, int shaderType, dx_constant_table** ppConstTable, dx_shader** ppShader)
{
    *ppShader = NULL;
    *ppConstTable = NULL;
    m_szShaderCompileErrors.clear();
    dx_shader* shader = dx_shader::create(GetDevice()->d3d11(), compiled, szProfile[0] == 'p', m_szShaderCompileErrors);
    if (!shader)
    {
        wchar_t temp[1024];
        swprintf(temp, 1024, L"Error compiling %hs %hs shader:\n\n%hs", szProfile, ShaderTypeName(shaderType), m_szShaderCompileErrors.c_str());
        dumpmsg(temp);
        AddError(temp, 8.0f, ERR_PRESET, true);
        return false;
    }

    *ppShader = shader;
    *ppConstTable = shader->constants();
    (*ppConstTable)->AddRef();
    return true;
}

bool CPlugin::BuildShaderText( const char* szOrigShaderText, const char* szFn, const char* szProfile, int shaderType, std::string& text )
{
    const char szWarpDefines[] = "#define rad _rad_ang.x\n"
                                 "#define ang _rad_ang.y\n"
                                 "#define uv _uv.xy\n"
                                 "#define uv_orig _uv.zw\n";
    const char szCompDefines[] = "#define rad _rad_ang.x\n"
                                 "#define ang _rad_ang.y\n"
                                 "#define uv _uv.xy\n"
                                 "#define uv_orig _uv.xy\n" //[sic]
                                 "#define hue_shader _vDiffuse.xyz\n";
    const char szWarpParams[] = "float4 _vDiffuse : COLOR, float4 _uv : TEXCOORD0, float2 _rad_ang : TEXCOORD1, out float4 _return_value : COLOR0";
    const char szCompParams[] = "float4 _vDiffuse : COLOR, float2 _uv : TEXCOORD0, float2 _rad_ang : TEXCOORD1, out float4 _return_value : COLOR0";
    const char szFirstLine[]  = "    float3 ret = 0;";
    const char szLastLine[]   = "    _return_value = float4(ret.xyz, _vDiffuse.w);";

    char szShaderText[128000];
    char temp[128000];
    int writePos = 0;

    // paste the universal #include
    lstrcpy(&szShaderText[writePos], m_szShaderIncludeText);  // first, paste in the contents of 'inputs.fx' before the actual shader text.  Has 13's and 10's.
    writePos += m_nShaderIncludeTextLen;

    // paste in any custom #defines for this shader type
    if (shaderType == SHADER_WARP && szProfile[0]=='p')
    {
        lstrcpy(&szShaderText[writePos], szWarpDefines);
        writePos += lstrlen(szWarpDefines);
    }
    else if (shaderType == SHADER_COMP && szProfile[0]=='p')
    {
        lstrcpy(&szShaderText[writePos], szCompDefines);
        writePos += lstrlen(szCompDefines);
    }

    // paste in the shader itself - converting LCC's to 13+10's.
    // avoid lstrcpy b/c it might not handle the linefeed stuff...?
    int shaderStartPos = writePos;
    {
        const char *s = szOrigShaderText;
        char *d = &szShaderText[writePos];
        while (*s)
        {
            if (*s == LINEFEED_CONTROL_CHAR)
            {
                *d++ = 13; writePos++;
                *d++ = 10; writePos++;
            }
            else
            {
                *d++ = *s; writePos++;
            }
            s++;
        }
        *d = 0; writePos++;
    }

    // strip out all comments - but cheat a little - start at the shader test.
    // (the include file was already stripped of comments)
    StripComments(&szShaderText[shaderStartPos]);

    /*{
        char* p = szShaderText;
        while (*p)
        {
            char buf[32];
            buf[0] = *p;
            buf[1] = 0;
            OutputDebugString(buf);
            if ((rand() % 9) == 0)
                Sleep(1);
            p++;
        }
        OutputDebugString("\n");
    }/**/

    //note: only do this stuff if type is WARP or COMP shader... not for blur, etc!
    //FIXME - hints on the inputs / output / samplers etc.
    //   can go in the menu header, NOT the preset!  =)
    //then update presets
    //  -> be sure to update the presets on disk AND THE DEFAULT SHADERS (for loading MD1 presets)
    //FIXME - then update auth. guide w/new examples,
    //   and a list of the invisible inputs (and one output) to each shader!
    //   warp: float2 uv, float2 uv_orig, rad, ang
    //   comp: float2 uv, rad, ang, float3 hue_shader
    // test all this string code in Debug mode - make sure nothing bad is happening

    /*
    1. paste warp or comp #defines
    2. search for "void" + whitespace + szFn + [whitespace] + '('
    3. insert params
    4. search for [whitespace] + ')'.
    5. search for final '}' (strrchr)
    6. back up one char, insert the Last Line, and add '}' and that's it.
    */
    if ((shaderType == SHADER_WARP || shaderType == SHADER_COMP) && szProfile[0]=='p')
    {
        char* p = &szShaderText[shaderStartPos];

        // seek to 'shader_body' and replace it with spaces
        while (*p && strncmp(p, "shader_body", 11))
            p++;
        if (*p)
        {
            for (int i=0; i<11; i++)
                *p++ = ' ';
        }
        else
            p = NULL;

        if (p)
        {
            // insert "void PS(...params...)\n"
            lstrcpy(temp, p);
            const char *params = (shaderType==SHADER_WARP) ? szWarpParams : szCompParams;
            sprintf(p, "void %s( %s )\n", szFn, params);
            p += lstrlen(p);
            lstrcpy(p, temp);

            // find the starting curly brace
            p = strchr(p, '{');
            if (p)
            {
                // skip over it
                p++;
                // then insert "float3 ret = 0;"
                lstrcpy(temp, p);
                sprintf(p, "%s\n", szFirstLine);
                p += lstrlen(p);
                lstrcpy(p, temp);

                // find the ending curly brace
                p = strrchr(p, '}');
                // add the last line - "    _return_value = float4(ret.xyz, _vDiffuse.w);"
                if (p)
                    sprintf(p, " %s\n}\n", szLastLine);
            }
        }

        if (!p)
        {
			wchar_t temp[512];
            swprintf(temp, 512, L"Error parsing %hs %hs shader", szProfile, ShaderTypeName(shaderType));
		    dumpmsg(temp);
            AddError(temp, 8.0f, ERR_PRESET, true);
		    return false;
        }
    }

    text = szShaderText;
    return true;
}

//----------------------------------------------------------------------

void CPlugin::CleanUpMyDX9Stuff(int final_cleanup)
{
    // Clean up all your DX9 and D3DX textures, fonts, buffers, etc. here.
    // EVERYTHING CREATED IN ALLOCATEMYDX9STUFF() SHOULD BE CLEANED UP HERE.
    // The input parameter, 'final_cleanup', will be 0 if this is
    //   a routine cleanup (part of a window resize or switch between
    //   fullscr/windowed modes), or 1 if this is the final cleanup
    //   and the plugin is exiting.  Note that even if it is a routine
    //   cleanup, *you still have to release ALL your DirectX stuff,
    //   because the DirectX device is being destroyed and recreated!*
    // Also set all the pointers back to NULL;
    //   this is important because if we go to reallocate the DX9
    //   stuff later, and something fails, then CleanUp will get called,
    //   but it will then be trying to clean up invalid pointers.)
    // The SafeRelease() and SafeDelete() macros make your code prettier;
    //   they are defined here in utility.h as follows:
    //       #define SafeRelease(x) if (x) {x->Release(); x=NULL;}
    //       #define SafeDelete(x)  if (x) {delete x; x=NULL;}
    // IMPORTANT:
    //   This function ISN'T only called when the plugin exits!
    //   It is also called whenever the user toggles between fullscreen and
    //   windowed modes, or resizes the window.  Basically, on these events,
    //   the base class calls CleanUpMyDX9Stuff before Reset()ing the DirectX
    //   device, and then calls AllocateMyDX9Stuff afterwards.



    // One funky thing here: if we're switching between fullscreen and windowed,
    //  or doing any other thing that causes all this stuff to get reloaded in a second,
    //  then if we were blending 2 presets, jump fully to the new preset.
    // Otherwise the old preset wouldn't get all reloaded, and it app would crash
    //  when trying to use its stuff.
    LoadPresetTick(true);
    // just force this:
    m_pState->m_bBlending = false;



    for (size_t i=0; i<m_textures.size(); i++)
        if (m_textures[i].texptr)
        {
            // notify all CShaderParams classes that we're releasing a bindable texture!!
            size_t N = global_CShaderParams_master_list.size();
            for (size_t j=0; j<N; j++)
                global_CShaderParams_master_list[j]->OnTextureEvict( m_textures[i].texptr );

            SafeRelease(m_textures[i].texptr);
        }
    m_textures.clear();

    // DON'T RELEASE blur textures - they were already released because they're in m_textures[].
    #if (NUM_BLUR_TEX>0)
        for (int i=0; i<NUM_BLUR_TEX; i++)
            m_lpBlur[i] = NULL;//SafeRelease(m_lpBlur[i]);
    #endif

    m_shaders.comp.Clear();
    m_shaders.warp.Clear();
    m_OldShaders.comp.Clear();
    m_OldShaders.warp.Clear();
    m_NewShaders.comp.Clear();
    m_NewShaders.warp.Clear();
    m_fallbackShaders_vs.comp.Clear();
    m_fallbackShaders_ps.comp.Clear();
    m_fallbackShaders_vs.warp.Clear();
    m_fallbackShaders_ps.warp.Clear();
    m_BlurShaders[0].vs.Clear();
    m_BlurShaders[0].ps.Clear();
    m_BlurShaders[1].vs.Clear();
    m_BlurShaders[1].ps.Clear();

    // 2. release stuff
    SafeRelease(m_lpVS[0]);
    SafeRelease(m_lpVS[1]);

	delete[] m_verts;
	m_verts = NULL;
	delete[] m_verts_temp;
	m_verts_temp = NULL;
	delete[] m_vertinfo;
	m_vertinfo = NULL;
	delete[] m_indices_list;
	m_indices_list = NULL;
	delete[] m_indices_strip;
	m_indices_strip = NULL;

    ClearErrors();
}

void CPlugin::MyRenderFn(int redraw)
{
	EnterCriticalSection(&g_cs);

    // Render a frame of animation here.
    // This function is called each frame just AFTER BeginScene().
    // For timing information, call 'GetTime()' and 'GetFps()'.
    // The usual formula is like this (but doesn't have to be):
    //   1. take care of timing/other paperwork/etc. for new frame
    //   2. clear the background
    //   3. get ready for 3D drawing
    //   4. draw your 3D stuff
    //   5. call PrepareFor2DDrawing()
    //   6. draw your 2D stuff (overtop of your 3D scene)
    // If the 'redraw' flag is 1, you should try to redraw
    //   the last frame; GetTime, GetFps, and GetFrame should
    //   all return the same values as they did on the last
    //   call to MyRenderFn().  Otherwise, the redraw flag will
    //   be zero, and you can draw a new frame.  The flag is
    //   used to force the desktop to repaint itself when
    //   running in desktop mode and Winamp is paused or stopped.

    //   1. take care of timing/other paperwork/etc. for new frame
    if (!redraw)
    {
        m_prev_time = GetTime(); // note: m_prev_time is not for general use!
        if (m_bPresetLockedByUser || m_bPresetLockedByCode)
        {
            // to freeze time (at current preset time value) when menus are up or Scroll Lock is on:
		    //m_fPresetStartTime += dt;
		    //m_fNextPresetTime += dt;
            // OR, to freeze time @ [preset] zero, so that when you exit menus,
            //   you don't run the risk of it changing the preset on you right away:
            m_fPresetStartTime = GetTime();
        	m_fNextPresetTime = -1.0f;		// flags UpdateTime() to recompute this.
        }

        //if (!m_bPresetListReady)
        //    UpdatePresetList(true);//UpdatePresetRatings(); // read in a few each frame, til they're all in
    }

    // 2. Clear the background:
    //DWORD clear_color = (m_fog_enabled) ? FOG_COLOR : 0xFF000000;
    //GetDevice()->Clear(0, 0, D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER, clear_color, 1.0f, 0);

    // 5. switch to 2D drawing mode.  2D coord system:
    //         +--------+ Y=-1
    //         |        |
    //         | screen |             Z=0: front of scene
    //         |        |             Z=1: back of scene
    //         +--------+ Y=1
    //       X=-1      X=1
    PrepareFor2DDrawing(GetDevice());

    if (!redraw)
        DoCustomSoundAnalysis();    // emulates old pre-vms milkdrop sound analysis

    RenderFrame(redraw);  // see milkdropfs.cpp

    if (!redraw)
    {
        m_nFramesSinceResize++;
        LoadPresetTick(false);
    }

    LeaveCriticalSection(&g_cs);
}

void CPlugin::AddError(const wchar_t* szMsg, float fDuration, int category, bool bBold)
{
    if (category == ERR_NOTIFY)
        ClearErrors(category);

    // Nothing shows the messages, so they only stay until they expire
    for (size_t i=m_errors.size(); i-- > 0; )
        if (m_errors[i].expireTime < GetTime())
            m_errors.erase(m_errors.begin() + i);

    assert(category != ERR_ALL);
    ErrorMsg x;
    x.msg = szMsg;
    x.birthTime = GetTime();
    x.expireTime = GetTime() + fDuration;
    x.category = category;
    x.bBold = bBold;
    m_errors.push_back(x);
}

void CPlugin::ClearErrors(int category)  // 0=all categories
{
    int N = m_errors.size();
    for (int i=0; i<N; i++)
    if (category==ERR_ALL || m_errors[i].category == category)
    {
        m_errors.erase(m_errors.begin() + i);
        i--;
        N--;
    }
}

void CPlugin::dumpmsg(const wchar_t *s)
{
    #if _DEBUG
        OutputDebugStringW(s);
        if (s[0])
        {
            int len = lstrlenW(s);
            if (s[len-1] != L'\n')
                OutputDebugStringW(L"\n");
        }
    #endif
}

void CPlugin::PrevPreset(float fBlendTime)
{
    if (m_bSequentialPresetOrder)
    {
		m_nCurrentPreset--;
		if (m_nCurrentPreset < m_nDirs)
            m_nCurrentPreset = m_nPresets-1;
        if (m_nCurrentPreset >= m_nPresets) // just in case
			m_nCurrentPreset = m_nDirs;

        wchar_t szFile[MAX_PATH];
        lstrcpyW(szFile, m_szPresetDir);	// note: m_szPresetDir always ends with '\'
        lstrcatW(szFile, m_presets[m_nCurrentPreset].szFilename.c_str());

    	LoadPreset(szFile, fBlendTime);
    }
    else
    {
        int prev = (m_presetHistoryPos-1 + PRESET_HIST_LEN) % PRESET_HIST_LEN;
        if (m_presetHistoryPos != m_presetHistoryBackFence)
        {
            m_presetHistoryPos = prev;
            LoadPreset( m_presetHistory[m_presetHistoryPos].c_str(), fBlendTime); 
        }
    }
}

void CPlugin::NextPreset(float fBlendTime)  // if not retracing our former steps, it will choose a random one.
{
    LoadRandomPreset(fBlendTime);
}

void CPlugin::LoadRandomPreset(float fBlendTime)
{
	// make sure file list is ok
	if (m_nPresets - m_nDirs == 0)
	{
			wchar_t buf[1024];
            swprintf(buf, 1024, L"ERROR: No preset files found in %s*.milk", m_szPresetDir);
            AddError(buf, 6.0f, ERR_MISC, true);
			return;
		}

    bool bHistoryEmpty = (m_presetHistoryFwdFence==m_presetHistoryBackFence);

    // if we have history to march back forward through, do that first
    if (!m_bSequentialPresetOrder)
    {
        int next = (m_presetHistoryPos+1) % PRESET_HIST_LEN;
        if (next != m_presetHistoryFwdFence && !bHistoryEmpty)
        {
            m_presetHistoryPos = next;
            LoadPreset( m_presetHistory[m_presetHistoryPos].c_str(), fBlendTime); 
            return;
        }
    }

	// --TEMPORARY--
	// this comes in handy if you want to mass-modify a batch of presets;
	// just automatically tweak values in Import, then they immediately get exported to a .MILK in a new dir.
	/*
	for (int i=0; i<m_nPresets; i++)
	{
		char szPresetFile[512];
		lstrcpy(szPresetFile, m_szPresetDir);	// note: m_szPresetDir always ends with '\'
		lstrcat(szPresetFile, m_pPresetAddr[i]);
		//CState newstate;
		m_state2.Import(szPresetFile, GetTime());

		lstrcpy(szPresetFile, "c:\\t7\\");
		lstrcat(szPresetFile, m_pPresetAddr[i]);
		m_state2.Export(szPresetFile);
	}
	*/
	// --[END]TEMPORARY--

	if (m_bSequentialPresetOrder)
	{
		m_nCurrentPreset++;
		if (m_nCurrentPreset < m_nDirs || m_nCurrentPreset >= m_nPresets)
			m_nCurrentPreset = m_nDirs;
	}
	else
	{
		// pick a random file
		if (!m_bEnableRating || (m_presets[m_nPresets - 1].fRatingCum < 0.1f))// || (m_nRatingReadProgress < m_nPresets))
		{
			m_nCurrentPreset = m_nDirs + (rand() % (m_nPresets - m_nDirs));
		}
		else
		{
			float cdf_pos = (rand() % 14345)/14345.0f*m_presets[m_nPresets - 1].fRatingCum;

			/*
			char buf[512];
			sprintf(buf, "max = %f, rand = %f, \tvalues: ", m_presets[m_nPresets - 1].fRatingCum, cdf_pos);
			for (int i=m_nDirs; i<m_nPresets; i++)
			{
				char buf2[32];
				sprintf(buf2, "%3.1f ", m_presets[i].fRatingCum);
				lstrcat(buf, buf2);
			}
			dumpmsg(buf);
			*/

			if (cdf_pos < m_presets[m_nDirs].fRatingCum)
			{
				m_nCurrentPreset = m_nDirs;
			}
			else
			{
				int lo = m_nDirs;
				int hi = m_nPresets;
				while (lo + 1 < hi)
				{
					int mid = (lo+hi)/2;
					if (m_presets[mid].fRatingCum > cdf_pos)
						hi = mid;
					else
						lo = mid;
				}
				m_nCurrentPreset = hi;
			}
		}
	}

	// m_pPresetAddr[m_nCurrentPreset] points to the preset file to load (w/o the path);
	// first prepend the path, then load section [preset00] within that file
	wchar_t szFile[MAX_PATH] = {0};
	lstrcpyW(szFile, m_szPresetDir);	// note: m_szPresetDir always ends with '\'
	lstrcatW(szFile, m_presets[m_nCurrentPreset].szFilename.c_str());

    if (!bHistoryEmpty)
        m_presetHistoryPos = (m_presetHistoryPos+1) % PRESET_HIST_LEN;

	LoadPreset(szFile, fBlendTime);
}

void CPlugin::RandomizeBlendPattern()
{
    if (!m_vertinfo)
        return;

    // note: we now avoid constant uniform blend b/c it's half-speed for shader blending.
    //       (both old & new shaders would have to run on every pixel...)
    int mixtype = 1 + (rand()%3);//rand()%4;

    if (mixtype==0)
    {
        // constant, uniform blend
        int nVert = 0;
	    for (int y=0; y<=m_nGridY; y++)
	    {
		    for (int x=0; x<=m_nGridX; x++)
		    {
                m_vertinfo[nVert].a = 1;
                m_vertinfo[nVert].c = 0;
			    nVert++;
            }
        }
    }
    else if (mixtype==1)
    {
        // directional wipe
        float ang = FRAND*6.28f;
        float vx = cosf(ang);
        float vy = sinf(ang);
        float band = 0.1f + 0.2f*FRAND; // 0.2 is good
        float inv_band = 1.0f/band;

        int nVert = 0;
	    for (int y=0; y<=m_nGridY; y++)
	    {
            float fy = (y/(float)m_nGridY)*m_fAspectY;
		    for (int x=0; x<=m_nGridX; x++)
		    {
                float fx = (x/(float)m_nGridX)*m_fAspectX;

                // at t==0, mix rangse from -10..0
                // at t==1, mix ranges from   1..11

                float t = (fx-0.5f)*vx + (fy-0.5f)*vy + 0.5f;
                t = (t-0.5f)/sqrtf(2.0f) + 0.5f;

                m_vertinfo[nVert].a = inv_band * (1 + band);
                m_vertinfo[nVert].c = -inv_band + inv_band*t;//(x/(float)m_nGridX - 0.5f)/band;
			    nVert++;
		    }
	    }
    }
    else if (mixtype==2)
    {
        // plasma transition
        float band = 0.12f + 0.13f*FRAND;//0.02f + 0.18f*FRAND;
        float inv_band = 1.0f/band;

        // first generate plasma array of height values
        m_vertinfo[                               0].c = FRAND;
        m_vertinfo[                        m_nGridX].c = FRAND;
        m_vertinfo[m_nGridY*(m_nGridX+1)           ].c = FRAND;
        m_vertinfo[m_nGridY*(m_nGridX+1) + m_nGridX].c = FRAND;
        GenPlasma(0, m_nGridX, 0, m_nGridY, 0.25f);

        // then find min,max so we can normalize to [0..1] range and then to the proper 'constant offset' range.
        float minc = m_vertinfo[0].c;
        float maxc = m_vertinfo[0].c;
        int x,y,nVert;

        nVert = 0;
	    for (y=0; y<=m_nGridY; y++)
	    {
		    for (x=0; x<=m_nGridX; x++)
            {
                if (minc > m_vertinfo[nVert].c)
                    minc = m_vertinfo[nVert].c;
                if (maxc < m_vertinfo[nVert].c)
                    maxc = m_vertinfo[nVert].c;
			    nVert++;
		    }
	    }

        float mult = 1.0f/(maxc-minc);
        nVert = 0;
	    for (y=0; y<=m_nGridY; y++)
	    {
		    for (x=0; x<=m_nGridX; x++)
            {
                float t = (m_vertinfo[nVert].c - minc)*mult;
                m_vertinfo[nVert].a = inv_band * (1 + band);
                m_vertinfo[nVert].c = -inv_band + inv_band*t;
                nVert++;
            }
        }
    }
    else if (mixtype==3)
    {
        // radial blend
        float band = 0.02f + 0.14f*FRAND + 0.34f*FRAND;
        float inv_band = 1.0f/band;
        float dir = (float)((rand()%2)*2 - 1);      // 1=outside-in, -1=inside-out

        int nVert = 0;
	    for (int y=0; y<=m_nGridY; y++)
	    {
            float dy = (y/(float)m_nGridY - 0.5f)*m_fAspectY;
		    for (int x=0; x<=m_nGridX; x++)
		    {
                float dx = (x/(float)m_nGridX - 0.5f)*m_fAspectX;
                float t = sqrtf(dx*dx + dy*dy)*1.41421f;
                if (dir==-1)
                    t = 1-t;

                m_vertinfo[nVert].a = inv_band * (1 + band);
                m_vertinfo[nVert].c = -inv_band + inv_band*t;
			    nVert++;
            }
        }
    }
}

void CPlugin::GenPlasma(int x0, int x1, int y0, int y1, float dt)
{
    int midx = (x0+x1)/2;
    int midy = (y0+y1)/2;
    float t00 = m_vertinfo[y0*(m_nGridX+1) + x0].c;
    float t01 = m_vertinfo[y0*(m_nGridX+1) + x1].c;
    float t10 = m_vertinfo[y1*(m_nGridX+1) + x0].c;
    float t11 = m_vertinfo[y1*(m_nGridX+1) + x1].c;

    if (y1-y0 >= 2)
    {
        if (x0==0)
            m_vertinfo[midy*(m_nGridX+1) + x0].c = 0.5f*(t00 + t10) + (FRAND*2-1)*dt*m_fAspectY;
        m_vertinfo[midy*(m_nGridX+1) + x1].c = 0.5f*(t01 + t11) + (FRAND*2-1)*dt*m_fAspectY;
    }
    if (x1-x0 >= 2)
    {
        if (y0==0)
            m_vertinfo[y0*(m_nGridX+1) + midx].c = 0.5f*(t00 + t01) + (FRAND*2-1)*dt*m_fAspectX;
        m_vertinfo[y1*(m_nGridX+1) + midx].c = 0.5f*(t10 + t11) + (FRAND*2-1)*dt*m_fAspectX;
    }

    if (y1-y0 >= 2 && x1-x0 >= 2)
    {
        // do midpoint & recurse:
        t00 = m_vertinfo[midy*(m_nGridX+1) + x0].c;
        t01 = m_vertinfo[midy*(m_nGridX+1) + x1].c;
        t10 = m_vertinfo[y0*(m_nGridX+1) + midx].c;
        t11 = m_vertinfo[y1*(m_nGridX+1) + midx].c;
        m_vertinfo[midy*(m_nGridX+1) + midx].c = 0.25f*(t10 + t11 + t00 + t01) + (FRAND*2-1)*dt;

        GenPlasma(x0, midx, y0, midy, dt*0.5f);
        GenPlasma(midx, x1, y0, midy, dt*0.5f);
        GenPlasma(x0, midx, midy, y1, dt*0.5f);
        GenPlasma(midx, x1, midy, y1, dt*0.5f);
    }
}

void CPlugin::LoadPreset(const wchar_t *szPresetFilename, float fBlendTime)
{
    // clear old error msg...
    if (m_nFramesSinceResize > 4)
    	ClearErrors(ERR_PRESET);

    // make sure preset still exists.  (might not if they are using the "back"/fwd buttons
    //  in RANDOM preset order and a file was renamed or deleted!)
    if (GetFileAttributesW(szPresetFilename) == 0xFFFFFFFF)
    {
        const wchar_t *p = wcsrchr(szPresetFilename, L'\\');
        p = (p) ? p+1 : szPresetFilename;
        wchar_t buf[1024];
		swprintf(buf, 1024, L"ERROR: preset not found: %s", p);
        AddError(buf, 6.0f, ERR_PRESET, true);
        return;
    }

    if ( !m_bSequentialPresetOrder )
    {
        // save preset in the history.  keep in mind - maybe we are searching back through it already!
        if ( m_presetHistoryFwdFence == m_presetHistoryPos )
        {
            // we're at the forward frontier; add to history
            m_presetHistory[m_presetHistoryPos] = szPresetFilename;
            m_presetHistoryFwdFence = (m_presetHistoryFwdFence+1) % PRESET_HIST_LEN;

            // don't let the two fences touch
            if (m_presetHistoryBackFence == m_presetHistoryFwdFence)
                m_presetHistoryBackFence = (m_presetHistoryBackFence+1) % PRESET_HIST_LEN;
        }
        else
        {
            // we're retracing our steps, either forward or backward...

        }
    }

    // if no preset was valid before, make sure there is no blend, because there is nothing valid to blend from.
    if (!wcscmp(m_pState->m_szDesc, INVALID_PRESET_DESC))
        fBlendTime = 0;

    // The preset's shaders compile on other threads, so the frames go on drawing the current preset.
    // The first frame after they compiled switches to the new preset, with a blend or at once.
    m_NewShaders.comp.Clear();
    m_NewShaders.warp.Clear();

    DWORD ApplyFlags = STATE_ALL;
    ApplyFlags ^= (m_bWarpShaderLock ? STATE_WARP : 0);
    ApplyFlags ^= (m_bCompShaderLock ? STATE_COMP : 0);

    m_pNewState->Import(szPresetFilename, GetTime(), m_pOldState, ApplyFlags);
    StartLoadingShaders(m_pNewState);

    m_nLoadingPreset = 1;
    m_fLoadingPresetBlendTime = fBlendTime;
    lstrcpyW(m_szLoadingPreset, szPresetFilename);
}

void CPlugin::OnFinishedLoadingPreset()
{
    // note: only used this if you loaded the preset *intact* (or mostly intact)

    m_nPresetsLoadedTotal++; //only increment this on COMPLETION of the load.
}

void CPlugin::LoadPresetTick(bool bWait)
{
    if (m_nLoadingPreset == 0 || (!bWait && !ShadersLoaded()))
        return;

    // The shaders compiled - apply the preset!
    FinishLoadingShaders(&m_NewShaders);
    lstrcpyW(m_szCurrentPresetFile, m_szLoadingPreset);
    m_szLoadingPreset[0] = 0;

    CState *temp = m_pState;
    m_pState = m_pOldState;
    m_pOldState = temp;

    temp = m_pState;
    m_pState = m_pNewState;
    m_pNewState = temp;

    if (m_fLoadingPresetBlendTime > 0)
    {
        RandomizeBlendPattern();
        m_pState->StartBlendFrom(m_pOldState, GetTime(), m_fLoadingPresetBlendTime);
    }

    m_fPresetStartTime = GetTime();
    m_fNextPresetTime = -1.0f;		// flags UpdateTime() to recompute this

    // release stuff from m_OldShaders, then move m_shaders to m_OldShaders, then load the new shaders.
    m_OldShaders.comp.Clear();
    m_OldShaders.warp.Clear();
    m_OldShaders = m_shaders;
    m_shaders = m_NewShaders;
    ForgetShaders(&m_NewShaders);

    m_nLoadingPreset = 0;
    OnFinishedLoadingPreset();
}

char* NextLine(char* p)
{
    // p points to the beginning of a line
    // we'll return a pointer to the first char of the next line
    // if we hit a NULL char before that, we'll return NULL.
    if (!p)
        return NULL;

    char* s = p;
    while (*s != '\r' && *s != '\n' && *s != 0)
        s++;

    while (*s == '\r' || *s == '\n')
        s++;

    if (*s==0)
        return NULL;

    return s;
}

static unsigned int WINAPI __UpdatePresetList(void* lpVoid)
{
    // NOTE - this is run in a separate thread!!!

    DWORD flags = (DWORD)(uintptr_t)lpVoid;
    bool bForce = (flags & 1) ? true : false;
    bool bTryReselectCurrentPreset = (flags & 2) ? true : false;

    WIN32_FIND_DATAW fd;
    ZeroMemory(&fd, sizeof(fd));
    HANDLE h = INVALID_HANDLE_VALUE;

    EnterCriticalSection(&g_cs);

    // if Mask (dir) changed, do a full re-scan;
    // if not, just finish our old scan.
    wchar_t szMask[MAX_PATH];
	swprintf(szMask, MAX_PATH, L"%s*.*", g_plugin->m_szPresetDir);  // cuz dirnames could have extensions, etc.
    if (bForce || !g_plugin->m_szUpdatePresetMask[0] || wcscmp(szMask, g_plugin->m_szUpdatePresetMask))
    {
        // if old dir was "" or the dir changed, reset our search
        if (h != INVALID_HANDLE_VALUE)
            FindClose(h);
        h = INVALID_HANDLE_VALUE;
        g_plugin->m_bPresetListReady = false;
        lstrcpyW(g_plugin->m_szUpdatePresetMask, szMask);
        ZeroMemory(&fd, sizeof(fd));

        g_plugin->m_nPresets = 0;
	    g_plugin->m_nDirs    = 0;
        g_plugin->m_presets.clear();

	    // find first .MILK file
	    //if( (hFile = _findfirst(szMask, &c_file )) != -1L )		// note: returns filename -without- path
	    if( (h = FindFirstFileW(g_plugin->m_szUpdatePresetMask, &fd )) == INVALID_HANDLE_VALUE )		// note: returns filename -without- path
        {
            // A folder that doesn't exist has no presets to list
            wchar_t buf[1024];
		    swprintf(buf, 1024, L"ERROR: No preset files OR DIRECTORIES found in %s*.*", g_plugin->m_szPresetDir);
            g_plugin->AddError(buf, 4.0f, ERR_MISC, true);
            g_plugin->m_bPresetListReady = true;
            LeaveCriticalSection(&g_cs);
            g_bThreadAlive = false;
            _endthreadex(0);
            return 0;
        }

        g_plugin->AddError(L"(scanning presets)", 8.0f, ERR_SCANNING_PRESETS, false);
    }

    if (g_plugin->m_bPresetListReady)
    {
        LeaveCriticalSection(&g_cs);
        g_bThreadAlive = false;
        _endthreadex(0);
        return 0;
    }

    int  nMaxPSVersion = g_plugin->m_nMaxPSVersion;
    wchar_t szPresetDir[MAX_PATH];
    lstrcpyW(szPresetDir, g_plugin->m_szPresetDir);

	LeaveCriticalSection(&g_cs);

    PresetList temp_presets;
    int temp_nDirs = 0;
    int temp_nPresets = 0;

    // scan for the desired # of presets, this call...
    while (!g_bThreadShouldQuit && h != INVALID_HANDLE_VALUE)
    {
		bool bSkip = false;
        bool bIsDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        float fRating = 0;

		wchar_t szFilename[512];
		lstrcpyW(szFilename, fd.cFileName);

		if (bIsDir)
		{
			// skip "." directory
			if (wcscmp(fd.cFileName, L".")==0)// || lstrlen(ffd.cFileName) < 1)
				bSkip = true;
			else
				swprintf(szFilename, 512, L"*%s", fd.cFileName);
		}
		else
		{
			// skip normal files not ending in ".milk"
			int len = lstrlenW(fd.cFileName);
			if (len < 5 || _wcsicmp(fd.cFileName + len - 5, L".milk") != 0)
				bSkip = true;

            // if it is .milk, make sure we know how to run its pixel shaders -
            // otherwise we don't want to show it in the preset list!
            if (!bSkip)
            {
                // If the first line of the file is not "MILKDROP_PRESET_VERSION XXX",
                //   then it's a MilkDrop 1 era preset, so it is definitely runnable. (no shaders)
                // Otherwise, check for the value "PSVERSION".  It will be 0, 2, or 3.
                //   If missing, assume it is 2.
                wchar_t szFullPath[MAX_PATH];
                swprintf(szFullPath, MAX_PATH, L"%s%s", szPresetDir, fd.cFileName);
                FILE* f = _wfopen(szFullPath, L"r");
                if (!f)
                    bSkip = true;
                else {
                    #define PRESET_HEADER_SCAN_BYTES 160
                    char szLine[PRESET_HEADER_SCAN_BYTES];
                    char *p = szLine;

                    int bytes_to_read = sizeof(szLine)-1;
                    int count = (int)fread(szLine, bytes_to_read, 1, f);
                    if (count < 1) {
                        fseek(f, 0, SEEK_SET);
                        count = (int)fread(szLine, 1, bytes_to_read, f);
                        szLine[ count ] = 0;
                    }
                    else
                        szLine[bytes_to_read-1] = 0;

                    bool bScanForPreset00AndRating = false;
                    bool bRatingKnown = false;

                    // try to read the PSVERSION and the fRating= value.
                    // most presets (unless hand-edited) will have these right at the top.
                    // if not, [at least for fRating] use GetPrivateProfileFloat to search whole file.
                    // read line 1
                    //p = NextLine(p);//fgets(p, sizeof(p)-1, f);
                    if (!strncmp(p, "MILKDROP_PRESET_VERSION", 23))
                    {
                        p = NextLine(p);//fgets(p, sizeof(p)-1, f);
                        int ps_version = 2;
                        if (p && !strncmp(p, "PSVERSION", 9))
                        {
                            sscanf_s(&p[10], "%d", &ps_version);
                            if (ps_version > nMaxPSVersion)
                                bSkip = true;
                            else
                            {
                                p = NextLine(p);//fgets(p, sizeof(p)-1, f);
                                bScanForPreset00AndRating = true;
                            }
                        }
                    }
                    else
                    {
                        // otherwise it's a MilkDrop 1 preset - we can run it.
                        bScanForPreset00AndRating = true;
                    }

                    // scan up to 10 more lines in the file, looking for [preset00] and fRating=...
                    // (this is WAY faster than GetPrivateProfileFloat, when it works!)
                    int reps = (bScanForPreset00AndRating) ? 10 : 0;
                    for (int z=0; z<reps; z++)
                    {
                        if (p && !strncmp(p, "[preset00]", 10))
                        {
                            p = NextLine(p);
                            if (p && !strncmp(p, "fRating=", 8))
                            {
                                _sscanf_l(&p[8], "%f", g_use_C_locale, &fRating);
                                bRatingKnown = true;
                                break;
                            }
                        }
                        p = NextLine(p);
                    }

                    fclose(f);

                    if (!bRatingKnown)
		                fRating = GetPrivateProfileFloatW(L"preset00", L"fRating", 3.0f, szFullPath);
                    fRating = max(0.0f, min(5.0f, fRating));
                }
            }
		}

		if (!bSkip)
		{
            float fPrevPresetRatingCum = 0;
            if (temp_nPresets > 0)
                fPrevPresetRatingCum += temp_presets[temp_nPresets-1].fRatingCum;

            PresetInfo x;
            x.szFilename  = szFilename;
            x.fRatingThis = fRating;
            x.fRatingCum  = fPrevPresetRatingCum + fRating;
            temp_presets.push_back(x);

			temp_nPresets++;
			if (bIsDir)
				temp_nDirs++;
        }

    	if (!FindNextFileW(h, &fd))
        {
        	FindClose(h);
            h = INVALID_HANDLE_VALUE;

            break;
        }

        // every so often, add some presets...
        #define PRESET_UPDATE_INTERVAL 64
        if (temp_nPresets == 30 || ((temp_nPresets % PRESET_UPDATE_INTERVAL)==0))
        {
	        EnterCriticalSection(&g_cs);

            //g_plugin->m_presets  = temp_presets;
            for (int i=g_plugin->m_nPresets; i<temp_nPresets; i++)
                g_plugin->m_presets.push_back(temp_presets[i]);
            g_plugin->m_nPresets = temp_nPresets;
            g_plugin->m_nDirs    = temp_nDirs;

            LeaveCriticalSection(&g_cs);
        }
    }

    if (g_bThreadShouldQuit)
    {
        // just abort... we are exiting the program or restarting the scan.
        g_bThreadAlive = false;
        _endthreadex(0);
        return 0;
    }

	EnterCriticalSection(&g_cs);

    //g_plugin->m_presets  = temp_presets;
    for (int i=g_plugin->m_nPresets; i<temp_nPresets; i++)
        g_plugin->m_presets.push_back(temp_presets[i]);
    g_plugin->m_nPresets = temp_nPresets;
    g_plugin->m_nDirs    = temp_nDirs;
    g_plugin->m_bPresetListReady = true;

    if (g_plugin->m_bPresetListReady && g_plugin->m_nPresets == 0)
    {
        // no presets OR directories found - weird - but it happens.
        wchar_t buf[1024];
		swprintf(buf, 1024, L"ERROR: No preset files OR DIRECTORIES found in %s*.*", g_plugin->m_szPresetDir);
        g_plugin->AddError(buf, 4.0f, ERR_MISC, true);
    	LeaveCriticalSection(&g_cs);
        g_bThreadAlive = false;
        _endthreadex(0);
        return 0;
    }

    if (g_plugin->m_bPresetListReady)
    {
    	g_plugin->MergeSortPresets(0, g_plugin->m_nPresets-1);

        // update cumulative ratings, since order changed...
        g_plugin->m_presets[0].fRatingCum = g_plugin->m_presets[0].fRatingThis;
        for (int i=0; i<g_plugin->m_nPresets; i++)
            g_plugin->m_presets[i].fRatingCum = i == 0 ? 0 : g_plugin->m_presets[i-1].fRatingCum + g_plugin->m_presets[i].fRatingThis;

        // clear the "scanning presets" msg
        g_plugin->ClearErrors(ERR_SCANNING_PRESETS);

	    // finally, try to re-select the most recently-used preset in the list
	    g_plugin->m_nPresetListCurPos = 0;
        if (bTryReselectCurrentPreset)
        {
	        if (g_plugin->m_szCurrentPresetFile[0])
	        {
		        // try to automatically seek to the last preset loaded
                wchar_t *p = wcsrchr(g_plugin->m_szCurrentPresetFile, L'\\');
                p = (p) ? (p+1) : g_plugin->m_szCurrentPresetFile;
		        for (int i=g_plugin->m_nDirs; i<g_plugin->m_nPresets; i++)
				{
                    if (wcscmp(p, g_plugin->m_presets[i].szFilename.c_str())==0) {
				        g_plugin->m_nPresetListCurPos = i;
                        break;
                    }
				}
	        }
        }
    }

    LeaveCriticalSection(&g_cs);

    g_bThreadAlive = false;
    _endthreadex(0);
    return 0;
}

void CPlugin::UpdatePresetList(bool bBackground, bool bForce, bool bTryReselectCurrentPreset)
{
    // note: if dir changed, make sure bForce is true!

    if (bForce)
    {
        if (g_bThreadAlive)
            CancelThread(3000);  // flags it to exit; the param is the # of ms to wait before forcefully killing it
    }
    else
    {
        if (bBackground && (g_bThreadAlive || m_bPresetListReady))
            return;
        if (!bBackground && m_bPresetListReady)
            return;
    }

    assert(!g_bThreadAlive);

    // spawn new thread:
    DWORD flags = (bForce ? 1 : 0) | (bTryReselectCurrentPreset ? 2 : 0);
    g_bThreadShouldQuit = false;
    g_bThreadAlive = true;
    g_hThread = (HANDLE)_beginthreadex(NULL,0,__UpdatePresetList,(void*)(uintptr_t)flags,0,0);

    if (!bBackground)
    {
        // crank up priority, wait for it to finish, and then return
	    SetThreadPriority(g_hThread,THREAD_PRIORITY_HIGHEST); //THREAD_PRIORITY_IDLE,    THREAD_PRIORITY_LOWEST,    THREAD_PRIORITY_NORMAL,    THREAD_PRIORITY_HIGHEST,

        // wait for it to finish
        while (g_bThreadAlive)
            Sleep(30);

        assert(g_hThread != INVALID_HANDLE_VALUE);
        CloseHandle(g_hThread);
        g_hThread = INVALID_HANDLE_VALUE;
    }
    else
    {
        // it will just run in the background til it finishes.
        // however, we want to wait until at least ~32 presets are found (or failure) before returning,
        // so we know we have *something* in the preset list to start with.

	    SetThreadPriority(g_hThread,THREAD_PRIORITY_HIGHEST); //THREAD_PRIORITY_IDLE,    THREAD_PRIORITY_LOWEST,    THREAD_PRIORITY_NORMAL,    THREAD_PRIORITY_HIGHEST,

        // wait until either the thread exits, or # of presets is >32, before returning.
        // also make sure you enter the CS whenever you check on it!
        // (thread will update preset list every so often, with the newest presets scanned in...)
        while (g_bThreadAlive)
        {
            Sleep(30);

	        EnterCriticalSection(&g_cs);
            int nPresets = g_plugin->m_nPresets;
	        LeaveCriticalSection(&g_cs);

            if (nPresets >= 30)
                break;
        }

        if (g_bThreadAlive)
        {
            // the load still takes a while even at THREAD_PRIORITY_ABOVE_NORMAL,
            // because it is waiting on the HDD so much...
            // but the OS is smart, and the CPU stays nice and zippy in other threads =)
        	SetThreadPriority(g_hThread,THREAD_PRIORITY_ABOVE_NORMAL); //THREAD_PRIORITY_IDLE,    THREAD_PRIORITY_LOWEST,    THREAD_PRIORITY_NORMAL,    THREAD_PRIORITY_HIGHEST,
        }
    }

    return;
}

void CPlugin::MergeSortPresets(int left, int right)
{
	// note: left..right range is inclusive
	int nItems = right-left+1;

	if (nItems > 2)
	{
		// recurse to sort 2 halves (but don't actually recurse on a half if it only has 1 element)
		int mid = (left+right)/2;
		/*if (mid   != left) */ MergeSortPresets(left, mid);
		/*if (mid+1 != right)*/ MergeSortPresets(mid+1, right);

		// then merge results
		int a = left;
		int b = mid + 1;
		while (a <= mid && b <= right)
		{
			bool bSwap;

			// merge the sorted arrays; give preference to strings that start with a '*' character
			int nSpecial = 0;
			if (m_presets[a].szFilename.c_str()[0] == '*') nSpecial++;
			if (m_presets[b].szFilename.c_str()[0] == '*') nSpecial++;

			if (nSpecial == 1)
			{
				bSwap = (m_presets[b].szFilename.c_str()[0] == '*');
			}
			else
			{
				bSwap = (mystrcmpiW(m_presets[a].szFilename.c_str(), m_presets[b].szFilename.c_str()) > 0);
			}

			if (bSwap)
			{
				PresetInfo temp = m_presets[b];
				for (int k=b; k>a; k--)
					m_presets[k] = m_presets[k-1];
				m_presets[a] = temp;
				mid++;
				b++;
			}
			a++;
		}
	}
	else if (nItems == 2)
	{
		// sort 2 items; give preference to 'special' strings that start with a '*' character
		int nSpecial = 0;
		if (m_presets[left].szFilename.c_str()[0] == '*') nSpecial++;
		if (m_presets[right].szFilename.c_str()[0] == '*') nSpecial++;

		if (nSpecial == 1)
		{
			if (m_presets[right].szFilename.c_str()[0] == '*')
			{
                PresetInfo temp = m_presets[left];
				m_presets[left] = m_presets[right];
				m_presets[right] = temp;
			}
		}
		else if (mystrcmpiW(m_presets[left].szFilename.c_str(), m_presets[right].szFilename.c_str()) > 0)
		{
            PresetInfo temp = m_presets[left];
			m_presets[left] = m_presets[right];
			m_presets[right] = temp;
		}
	}
}

void CPlugin::DoCustomSoundAnalysis()
{
    memcpy(mysound.fWave[0], m_sound.fWaveform[0], sizeof(float)*576);
    memcpy(mysound.fWave[1], m_sound.fWaveform[1], sizeof(float)*576);

    // do our own [UN-NORMALIZED] fft
	float fWaveLeft[576];
	int i;
	for (i=0; i<576; i++)
        fWaveLeft[i] = m_sound.fWaveform[0][i];

	memset(mysound.fSpecLeft, 0, sizeof(float)*MY_FFT_SAMPLES);

	myfft.time_to_frequency_domain(fWaveLeft, mysound.fSpecLeft);
	//for (i=0; i<MY_FFT_SAMPLES; i++) fSpecLeft[i] = sqrtf(fSpecLeft[i]*fSpecLeft[i] + fSpecTemp[i]*fSpecTemp[i]);

	// sum spectrum up into 3 bands
	for (i=0; i<3; i++)
	{
		// note: only look at bottom half of spectrum!  (hence divide by 6 instead of 3)
		int start = MY_FFT_SAMPLES*i/6;
		int end   = MY_FFT_SAMPLES*(i+1)/6;
		int j;

		mysound.imm[i] = 0;

		for (j=start; j<end; j++)
			mysound.imm[i] += mysound.fSpecLeft[j];
	}

	// do temporal blending to create attenuated and super-attenuated versions
	for (i=0; i<3; i++)
	{
        float rate;

		if (mysound.imm[i] > mysound.avg[i])
			rate = 0.2f;
		else
			rate = 0.5f;
        rate = AdjustRateToFPS(rate, 30.0f, GetFps());
        mysound.avg[i] = mysound.avg[i]*rate + mysound.imm[i]*(1-rate);

		if (GetFrame() < 50)
			rate = 0.9f;
		else
			rate = 0.992f;
        rate = AdjustRateToFPS(rate, 30.0f, GetFps());
        mysound.long_avg[i] = mysound.long_avg[i]*rate + mysound.imm[i]*(1-rate);


		// also get bass/mid/treble levels *relative to the past*
		if (fabsf(mysound.long_avg[i]) < 0.001f)
			mysound.imm_rel[i] = 1.0f;
		else
			mysound.imm_rel[i]  = mysound.imm[i] / mysound.long_avg[i];

		if (fabsf(mysound.long_avg[i]) < 0.001f)
			mysound.avg_rel[i]  = 1.0f;
		else
			mysound.avg_rel[i]  = mysound.avg[i] / mysound.long_avg[i];
	}
}

void CPlugin::GenWarpPShaderText(char *szShaderText, float decay, bool bWrap)
{
    // find the pixel shader body and replace it with custom code.

    lstrcpy(szShaderText, m_szDefaultWarpPShaderText);
    char LF = LINEFEED_CONTROL_CHAR;
    char *p = strrchr( szShaderText, '{' );
    if (!p)
        return;
    p++;
    p += sprintf(p, "%c", 1);

    p += sprintf(p, "    // sample previous frame%c", LF);
    p += sprintf(p, "    ret = tex2D( sampler%s_main, uv ).xyz;%c", bWrap ? "" : "_fc", LF);
    p += sprintf(p, "    %c", LF);
    p += sprintf(p, "    // darken (decay) over time%c", LF);
    p += sprintf(p, "    ret *= %.2f; //or try: ret -= 0.004;%c", decay, LF);
    //p += sprintf(p, "    %c", LF);
    //p += sprintf(p, "    ret.w = vDiffuse.w; // pass alpha along - req'd for preset blending%c", LF);
    p += sprintf(p, "}%c", LF);
}

void CPlugin::GenCompPShaderText(char *szShaderText, float brightness, float ve_alpha, float ve_zoom, int ve_orient, float hue_shader, bool bBrighten, bool bDarken, bool bSolarize, bool bInvert)
{
    // find the pixel shader body and replace it with custom code.

    lstrcpy(szShaderText, m_szDefaultCompPShaderText);
    char LF = LINEFEED_CONTROL_CHAR;
    char *p = strrchr( szShaderText, '{' );
    if (!p)
        return;
    p++;
    p += sprintf(p, "%c", 1);

    if (ve_alpha > 0.001f)
    {
        int orient_x = (ve_orient %  2) ? -1 : 1;
        int orient_y = (ve_orient >= 2) ? -1 : 1;
        p += sprintf(p, "    float2 uv_echo = (uv - 0.5)*%.3f*float2(%d,%d) + 0.5;%c", 1.0f/ve_zoom, orient_x, orient_y, LF);
        p += sprintf(p, "    ret = lerp( tex2D(sampler_main, uv).xyz, %c", LF);
        p += sprintf(p, "                tex2D(sampler_main, uv_echo).xyz, %c", LF);
        p += sprintf(p, "                %.2f %c", ve_alpha, LF);
        p += sprintf(p, "              ); //video echo%c", LF);
        p += sprintf(p, "    ret *= %.2f; //gamma%c", brightness, LF);
    }
    else
    {
        p += sprintf(p, "    ret = tex2D(sampler_main, uv).xyz;%c", LF);
        p += sprintf(p, "    ret *= %.2f; //gamma%c", brightness, LF);
    }
    if (hue_shader >= 1.0f)
        p += sprintf(p, "    ret *= hue_shader; //old hue shader effect%c", LF);
    else if (hue_shader > 0.001f)
        p += sprintf(p, "    ret *= %.2f + %.2f*hue_shader; //old hue shader effect%c", 1-hue_shader, hue_shader, LF);

    if (bBrighten)
        p += sprintf(p, "    ret = sqrt(ret); //brighten%c", LF);
    if (bDarken)
        p += sprintf(p, "    ret *= ret; //darken%c", LF);
    if (bSolarize)
        p += sprintf(p, "    ret = ret*(1-ret)*4; //solarize%c", LF);
    if (bInvert)
        p += sprintf(p, "    ret = 1 - ret; //invert%c", LF);
    //p += sprintf(p, "    ret.w = vDiffuse.w; // pass alpha along - req'd for preset blending%c", LF);
    p += sprintf(p, "}%c", LF);
}

