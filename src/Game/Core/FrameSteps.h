// New (not PC's): the game runs in steps of 1/30 s and the picture is drawn at the display's rate, each picture
// between the last two steps (docs/frame-steps.md). PC runs a whole step of the game for every picture.
#pragma once

#include <rwcore.h>

#include "dma.h"
#include "../Maths/Vector.h"

class CEntity;

class CFrameSteps
{
public:
    // the frame about to start: whether the game runs a step in it (CTimer::Update has then been called)
    static bool BeginFrame();
    // after the step's CGame::Process, ahead of CRenderer::ConstructRenderList: the last step's view, which the render
    // list has to cover too, as the pictures go from it to this step's
    static void BeginScene();
    // the step is done: the scene is ready to be drawn, or there's none (a dark screen, the menu)
    static void EndStep(bool bScene);
    // whether the last step left a scene to draw
    static bool IsSceneReady() { return ms_bScene; }
    // whether this frame draws a step's scene again: what the first drawing used up is put back by CPicture
    static bool IsRepeat() { return ms_bRepeat; }
    // forgets the steps, so the next frame runs one: the world is about to go
    static void Reset();

    // the entity whose PreRender runs: the shadows and lights it stores are followed by it from step to step
    static void SetStoringEntity(CEntity *pEntity) { ms_pStoringEntity = pEntity; }
    static CEntity *GetStoringEntity() { return ms_pStoringEntity; }

    // how much older than the last step the picture is, in seconds: particles are drawn where they were then
    static float GetPictureDelay() { return ms_fPictureDelay; }
    // how much wider the world is scanned, as a factor on the view's half width (BeginScene)
    static float GetScanWidth() { return ms_fScanWidth; }

    // while one exists the game's state is the picture's: the clock, the camera, the entities' and the effects' places.
    // Its destructor puts the step's back
    class CPicture
    {
        bool m_bActive;

    public:
        CPicture();
        ~CPicture();
    };

private:
    static bool ms_bScene;
    static bool ms_bRepeat;
    static CEntity *ms_pStoringEntity;
    static float ms_fPictureDelay;
    static float ms_fScanWidth;
};
