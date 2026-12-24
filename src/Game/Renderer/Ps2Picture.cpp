#include "Ps2Picture.h"
#include "Draw.h"
#include "../Core/TimeCycle.h"
#include "../FrontEnd/Frontend.h"
#include "../skeleton/skeleton.h"
#include "../win/osw.h"
#include <stdio.h>
#include <windows.h>

bool ReadRegistryNumber(const char *name, int32 *value);  // osw.cpp's (osw_linux.cpp's): sa.ini's
LONG WriteRegistryString(const char *name, const char *value);

struct Ps2Setting
{
    const char *pName;  // sa.ini's key
    int32 Count;
    int32 Default, Original;  // "Like the Original PS2" sets Original
    const char *Texts[3];
    int32 Chosen;  // -1 until read
};
static Ps2Setting Ps2Settings[PS2_SETTING_COUNT] = {
    {"PS2Graphics", 2, 0, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2ColourTone", 2, 0, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2Resolution", NUM_PS2_RESOLUTIONS, PS2_RESOLUTION_ORIGINAL, PS2_RESOLUTION_ORIGINAL,
     {"PS2_R0", "PS2_R1", "PS2_R2"}, -1},
    {"PS2Shape", 2, 1, 1, {"PS2_S0", "PS2_S1", NULL}, -1},
    {"PS2Softening", 2, 1, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2SharpScaling", 2, 0, 0, {"PS2_C0", "PS2_C1", NULL}, -1},
    {"PS2Colours16Bit", 2, 0, 0, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2AlphaTest", 2, 1, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2SharpHUD", 2, 1, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2Glow", 2, 1, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2Coronas", 2, 1, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
    {"PS2Haze", 2, 1, 1, {"FEM_OFF", "FEM_ON", NULL}, -1},
};

static void (*gpPicture)(int bBegin);
bool CPs2Picture::ms_bDrawing;
bool CPs2Picture::ms_bDrawing43;

int32 CPs2Picture::GetSetting(int32 Setting)
{
    Ps2Setting &s = Ps2Settings[Setting];
    if (s.Chosen < 0)
    {
        int32 value;
        if (!ReadRegistryNumber(s.pName, &value))
            SetSetting(Setting, s.Default);  // written, so the choice is there to find
        else
            s.Chosen = value >= 0 && value < s.Count ? value : s.Default;
    }
    return s.Chosen;
}

void CPs2Picture::SetSetting(int32 Setting, int32 value)
{
    char text[8];
    Ps2Settings[Setting].Chosen = value;
    sprintf(text, "%d", (int)value);
    WriteRegistryString(Ps2Settings[Setting].pName, text);
    if (Setting == PS2_SETTING_COLOUR_TONE)
        CTimeCycle::UsePs2Alphas(value != 0);
}

// The colour tone has its own gamma ramp (CGamma::setGamma): sets it again after a change in the menu
static void UpdateGamma() { gamma.setGamma(FrontEndMenuManager.m_field3c / BRIGHTNESS_GAMMA_SCALE, true); }

void CPs2Picture::ChangeSetting(int32 Setting, int8 direction)
{
    const int32 count = Ps2Settings[Setting].Count;
    SetSetting(Setting, (GetSetting(Setting) + (direction < 0 ? count - 1 : 1)) % count);
    if (Setting == PS2_SETTING_COLOUR_TONE)
        UpdateGamma();
}

void CPs2Picture::SetLikeOriginal()
{
    for (int32 i = 0; i < PS2_SETTING_COUNT; i++)
        SetSetting(i, Ps2Settings[i].Original);
    UpdateGamma();
}

const char *CPs2Picture::GetSettingText(int32 Setting) { return Ps2Settings[Setting].Texts[GetSetting(Setting)]; }

bool CPs2Picture::IsAvailable() { return gpPicture != NULL; }

bool CPs2Picture::Is43()
{
    return IsOn() && GetSetting(PS2_SETTING_SHAPE) != 0 &&
           RsGlobal.screenWidth > RsGlobal.screenHeight * DEFAULT_ASPECTRATIO + 1.0f;
}

void CPs2Picture::Begin()
{
    if (!IsOn())
        return;
    gpPicture(1);
    ms_bDrawing = true;
    ms_bDrawing43 = Is43();
}

void CPs2Picture::EndScene()
{
    if (GetSetting(PS2_SETTING_SHARP_HUD) != 0)
        EndHud();
}

void CPs2Picture::EndHud()
{
    if (!ms_bDrawing)
        return;
    gpPicture(0);
    ms_bDrawing = false;
    ms_bDrawing43 = false;
}

extern "C" void PortSetPs2Picture(void (*pPicture)(int bBegin)) { gpPicture = pPicture; }

extern "C" void PortGetPs2Options(CPs2PictureOptions *pOptions)
{
    const int32 resolution = CPs2Picture::GetSetting(PS2_SETTING_RESOLUTION);
    const int32 times = resolution == PS2_RESOLUTION_SCREEN ? 0 : resolution + 1;
    pOptions->Enabled = CPs2Picture::IsOn();
    pOptions->Width = 640 * times;
    pOptions->Height = 448 * times;
    pOptions->Softening = CPs2Picture::GetSetting(PS2_SETTING_SOFTENING) != 0;
    pOptions->Colours16 = CPs2Picture::GetSetting(PS2_SETTING_COLOURS16) != 0;
    pOptions->SharpScaling = CPs2Picture::GetSetting(PS2_SETTING_SCALING) != 0;
    pOptions->AlphaTest = CPs2Picture::GetSetting(PS2_SETTING_ALPHA_TEST) != 0;
    pOptions->Light = CPs2Picture::GetSetting(PS2_SETTING_COLOUR_TONE) != 0;
    pOptions->Aspect = CPs2Picture::Is43() ? DEFAULT_ASPECTRATIO : 0.0f;
}
