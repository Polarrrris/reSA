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
    PS2_SETTING_CORONAS,  // the same: glows with a line of sight check aren't cut by what is in front
    PS2_SETTING_HAZE,  // the same: the console's own view distances by area
    PS2_SETTING_DRAW_DISTANCE,  // with the graphics; the same: how far away the map's models are drawn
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
    bool Light;  // enabled or not: buildings' light on all of them, and up to twice a texture's own colour
    float Aspect;  // 0: the whole screen
};
// One of the console's own passes over the finished scene, as in its GS commands: 640x448 pixels from the top left, 128 is
// a colour's 1.0
enum
{
    PS2_PASS_FILTER,
    PS2_PASS_GLOW,
    PS2_PASS_HEAT_HAZE
};
#define PS2_SCREEN_WIDTH 640
#define PS2_SCREEN_HEIGHT 448
#define NUM_PS2_HEAT_HAZE_PARTICLES 120
struct CPs2Pass
{
    int32 Kind;
    int32 Colour1[3], Colour2[3];  // the filter's
    int32 Limit;  // the glow's
    int32 Strength;  // the second colour's, the glow's or the haze's
    int32 RenderSize, ScanSize;  // the haze's squares, and what each shows of the scene
    int32 NumParticles;
    int16 Particles[NUM_PS2_HEAT_HAZE_PARTICLES][4];  // x and y of both
};
// A renderer that can draw the picture gives its functions as it opens: 1 begins it, 0 ends it, and the passes in between.
// Without them, only the colour tone works
// pColours: whether the models drawn next carry the console's own colours (CPs2Picture::ConsoleColours)
extern "C" void PortSetPs2Picture(void (*pPicture)(int bBegin), void (*pPass)(const CPs2Pass *pPass),
                                  void (*pColours)(int bConsole));
extern "C" void PortGetPs2Options(CPs2PictureOptions *pOptions);

// The console's light, measured or its stream.ini's
#define PS2_AMBIENT_MULT 2.0f
// the Draw Distance setting's on the console (PC starts with 1.2)
#define PS2_LOD_DIST_SCALE 1.0f
#define PS2_EXTRA_MULT_CHANGE_RATE 0.0008f
#define PS2_EXTRA_MULT_BASE_MULT 0.4f
// what makes PC's gamma ramp the identity at the brightness slider's middle: 1.2 - 0.7 * 0.5 there
#define PS2_GAMMA_EXPONENT_SHIFT 0.15f

class CPs2Picture
{
public:
    static int32 GetSetting(int32 Setting);
    static void SetSetting(int32 Setting, int32 value);
    static void ChangeSetting(int32 Setting, int8 direction);
    static void SetLikeOriginal();
    static const char *GetSettingText(int32 Setting);  // the GXT key of its value

    static bool UsePs2Haze()
    {
        return GetSetting(PS2_SETTING_COLOUR_TONE) != 0 && GetSetting(PS2_SETTING_HAZE) != 0;
    }
    static bool UsePs2Coronas()
    {
        return GetSetting(PS2_SETTING_COLOUR_TONE) != 0 && GetSetting(PS2_SETTING_CORONAS) != 0;
    }

    static bool IsAvailable();
    static bool IsOn() { return IsAvailable() && GetSetting(PS2_SETTING_GRAPHICS) != 0; }
    static bool UsePs2DrawDistance() { return IsOn() && GetSetting(PS2_SETTING_DRAW_DISTANCE) != 0; }
    // the picture has black at its sides: on a screen wider than 4:3 only
    static bool Is43();
    // and is being drawn, on the whole of the screen's coordinates: the renderer narrows it
    static bool IsDrawing43() { return ms_bDrawing43; }
    static bool IsDrawing() { return ms_bDrawing; }

    // while it is drawn: CPostEffects' colour filter, glow and heat haze as the console does them
    static void ColourFilter(const RwRGBA &col1, const RwRGBA &col2);
    static void Glow(int32 limit);
    static void HeatHaze(float intensity);
    // and between the two calls a prelit model's material colour is what the console's GS gets: 128 is a whole colour and
    // a whole alpha, up to 255, and no light is added to it
    static void ConsoleColours(bool bConsole);

    static void Begin();
    static void EndScene();  // the end, if the HUD is drawn sharp
    static void EndHud();

private:
    static bool ms_bDrawing;
    static bool ms_bDrawing43;
};
