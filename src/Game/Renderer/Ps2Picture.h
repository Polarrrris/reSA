#pragma once

#include "../Core/dma.h"

// The PlayStation 2's picture (docs/ps2-picture.md): the 3D scene is drawn at the console's size and put on the screen
// as its video output did, and the weather's colours are applied at the console's strength. Not PC's.
// The menu's PS2 Graphics page (Menus.cpp), kept in sa.ini's [Display]
enum ePs2Setting
{
    PS2_SETTING_GRAPHICS,
    PS2_SETTING_COLOUR_TONE,  // works without the others, on every renderer
    PS2_SETTING_RESOLUTION,
    PS2_SETTING_SHAPE,
    PS2_SETTING_SOFTENING,
    PS2_SETTING_SCALING,
    PS2_SETTING_COLOURS16,
    PS2_SETTING_ALPHA_TEST,
    PS2_SETTING_SHARP_HUD,
    PS2_SETTING_GLOW,  // with the colour tone; sa.ini's only, the menu's page is full
    PS2_SETTING_COUNT
};
enum
{
    PS2_RESOLUTION_ORIGINAL,
    PS2_RESOLUTION_DOUBLE,
    PS2_RESOLUTION_SCREEN,
    NUM_PS2_RESOLUTIONS
};

// What the renderer needs to know, read on the main thread at each flip
struct CPs2PictureOptions
{
    bool Enabled;
    UInt32 Width, Height;  // 0: the screen's
    bool Softening, Colours16, SharpScaling, AlphaTest;
    float Aspect;  // 0: the whole screen
};
// A renderer that can draw the picture gives its function as it opens: 1 begins it, 0 ends it. Without one, only the
// colour tone works
extern "C" void PortSetPs2Picture(void (*pPicture)(int bBegin));
extern "C" void PortGetPs2Options(CPs2PictureOptions *pOptions);

class CPs2Picture
{
public:
    static int32 GetSetting(int32 Setting);
    static void SetSetting(int32 Setting, int32 value);
    static void ChangeSetting(int32 Setting, int8 direction);
    static void SetLikeOriginal();
    static const char *GetSettingText(int32 Setting);  // the GXT key of its value

    static bool IsAvailable();
    static bool IsOn() { return IsAvailable() && GetSetting(PS2_SETTING_GRAPHICS) != 0; }
    // the picture has black at its sides: on a screen wider than 4:3 only
    static bool Is43();
    // and is being drawn, on the whole of the screen's coordinates: the renderer narrows it
    static bool IsDrawing43() { return ms_bDrawing43; }

    static void Begin();
    static void EndScene();  // the end, if the HUD is drawn sharp
    static void EndHud();

private:
    static bool ms_bDrawing;
    static bool ms_bDrawing43;
};
