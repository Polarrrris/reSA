// New (not PC's): see FrameSteps.h and docs/frame-steps.md. The names here are ours
#include "FrameSteps.h"
#include <math.h>
#include <rphanim.h>
#include <rpworld.h>
#include <stdlib.h>
#include <string.h>
#include "Camera.h"
#include "Physical.h"
#include "Renderer.h"
#include "RotationBetween.h"
#include "Timer.h"
#include "ropes.h"
#include "../Animation/CutsceneMgr.h"
#include "../Control/pickups.h"
#include "../FrontEnd/Frontend.h"
#include "../FrontEnd/Radar.h"
#include "../ModelInfo/VehicleModelInfo.h"
#include "../Objects/BreakObject.h"
#include "../Peds/Ped.h"
#include "../Renderer/Coronas.h"
#include "../Renderer/Draw.h"
#include "../Renderer/PostEffects.h"
#include "../Renderer/Shadows.h"
#include "../Renderer/birds.h"
#include "../Renderer/glass.h"
#include "../Renderer/pointlights.h"
#include "../Renderer/specialfx.h"
#include "../Renderer/watercannon.h"
#include "../RwStuff/VisibilityPlugins.h"
#include "../RwStuff/handy.h"
#include "../Vehicles/Bike.h"
#include "../Vehicles/Heli.h"
#include "../Vehicles/WaterLevel.h"
#include "../Weapons/WeaponEffects.h"

int32 GetFrameLimit();  // Frontend_PC.cpp's: the pictures a second the player chose, 0 without a limit

#define STEPS_PER_SECOND 30
static const double STEP_MS = 1000.0 / STEPS_PER_SECOND;
// where the average time between pictures (as a share of a step) says the machine can't draw more pictures than there
// are steps, and where it says it can again
#define SLOW_FROM 1.0
#define SLOW_UNTIL 0.9
// the pictures' delay behind the game grows and shrinks by this share of the time that passes, too little to be seen
#define DELAY_CHANGE 0.1
// nothing moves this far in a step: what did was put there (240 m/s)
#define JUMP_DIST 8.0f
#define CAMERA_JUMP_DIST 20.0f

bool CFrameSteps::ms_bScene;
bool CFrameSteps::ms_bRepeat;
CEntity *CFrameSteps::ms_pStoringEntity;
float CFrameSteps::ms_fPictureDelay;
float CFrameSteps::ms_fScanWidth = 1.0f;

// The pictures' timing: all in milliseconds of real time
static bool gBetween;         // pictures are drawn between the steps (not in the menu, a pause, or at a limit of 30)
static bool gSlow;            // fewer pictures than steps: every picture has its step, as long as the picture took
static bool gHasStep;         // a step has run since Reset
static bool gHasPrevious;     // and one before it, whose places are known
static bool gDrawn;           // the step's scene has been drawn
static double gAverageMs = STEP_MS * 0.5;  // between pictures
static double gDelayMs;       // how far the pictures are behind the game: a step when drawn between the steps
static double gStepMs;        // the last step's length
static double gSinceStepMs;   // from the last step to this picture
static float gAlpha = 1.0f;   // this picture's place between the last step but one (0) and the last (1)

// ---------------------------------------------------------------------------------------------------------------------
// Places

// a matrix's axes and position, RenderWare's or the game's
struct Place
{
    CVector axis[3];
    CVector pos;
};

static void ReadPlace(Place *pPlace, const RwMatrix *pMatrix)
{
    pPlace->axis[0] = pMatrix->right;
    pPlace->axis[1] = pMatrix->up;
    pPlace->axis[2] = pMatrix->at;
    pPlace->pos = pMatrix->pos;
}

static void WritePlace(RwMatrix *pMatrix, const Place &place)
{
    pMatrix->right = place.axis[0];
    pMatrix->up = place.axis[1];
    pMatrix->at = place.axis[2];
    pMatrix->pos = place.pos;
}

static void ReadPlace(Place *pPlace, const CMatrix &mat)
{
    pPlace->axis[0] = mat.GetRight();
    pPlace->axis[1] = mat.GetForward();
    pPlace->axis[2] = mat.GetUp();
    pPlace->pos = mat.GetTranslate();
}

static void WritePlace(CMatrix *pMat, const Place &place)
{
    pMat->GetRight() = place.axis[0];
    pMat->GetForward() = place.axis[1];
    pMat->GetUp() = place.axis[2];
    pMat->GetTranslate() = place.pos;
}

static bool SamePlace(const Place &a, const Place &b) { return memcmp(&a, &b, sizeof(Place)) == 0; }

static CVector Between(const CVector &from, const CVector &to, float alpha) { return from + (to - from) * alpha; }

// The place between two: each axis goes straight from one to the other and keeps its length, which for the turns of a
// step (up to 60 degrees) is the rotation between them, and takes scales and mirrored matrices too. A wheel's bigger
// turns go through quaternions, the shorter way round (RotationBetween.h)
static void PlaceBetween(Place *pResult, const Place &from, const Place &to, float alpha)
{
    pResult->pos = Between(from.pos, to.pos, alpha);

    bool bBigTurn = false;
    for (int32 i = 0; i < 3; i++)
    {
        const float fromSqr = from.axis[i].MagnitudeSqr();
        const float toSqr = to.axis[i].MagnitudeSqr();
        const float dot = DotProduct(from.axis[i], to.axis[i]);
        if (dot <= 0.0f || dot * dot < 0.25f * fromSqr * toSqr)
        {
            bBigTurn = true;
            break;
        }
        const CVector axis = Between(from.axis[i], to.axis[i], alpha);
        pResult->axis[i] = axis * sqrtf((fromSqr + (toSqr - fromSqr) * alpha) / axis.MagnitudeSqr());
    }
    if (!bBigTurn)
        return;

    float turn[2][3][3], result[3][3];
    for (int32 i = 0; i < 3; i++)
    {
        const CVector &a = from.axis[i], &b = to.axis[i];
        turn[0][i][0] = a.x, turn[0][i][1] = a.y, turn[0][i][2] = a.z;
        turn[1][i][0] = b.x, turn[1][i][1] = b.y, turn[1][i][2] = b.z;
    }
    if (RotationBetween::Mix(result, turn[0], turn[1], alpha))
    {
        for (int32 i = 0; i < 3; i++)
            pResult->axis[i] = CVector(result[i][0], result[i][1], result[i][2]);
        return;
    }
    for (int32 i = 0; i < 3; i++)
        pResult->axis[i] = to.axis[i];
}

// a growing array of plain records; C++98 and no exceptions, so malloc's
template <typename T>
struct Records
{
    T *items;
    int32 count, capacity;
    T *Add(int32 number)
    {
        if (count + number > capacity)
        {
            capacity = (count + number) * 2;
            items = (T *)realloc(items, capacity * sizeof(T));
        }
        T *pFirst = items + count;
        count += number;
        return pFirst;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Entities: the matrices of the frames that place their models, a ped's bones and the game's own matrices

struct FrameRecord
{
    RwFrame *pFrame;
    int32 parent;   // in the entity's records, -1 for the root
    bool bUsed;     // has a model on it, or on a frame below it
    bool bMoved;    // in its parent, since the step before
    Place from, to;
    RwMatrix ltm;   // the step's
};

// a matrix on its own: a bone's, or one of the game's
struct PlaceRecord
{
    bool bMoved;
    Place from, to;
};

#define GAME_MATRICES 2  // the entity's, and the one a bike leans with
struct EntityRecord
{
    CEntity *pEntity;
    RwObject *pObject;
    int32 firstFrame, numFrames;
    RwMatrix *pBones;
    int32 firstBone, numBones;
    CMatrix *pMats[GAME_MATRICES];
    PlaceRecord mats[GAME_MATRICES];
    bool bMoved;
};

#define ENTITY_TABLE_SIZE 4096  // a power of 2, well over the entities a scene has
struct StepRecords
{
    Records<EntityRecord> entities;
    Records<FrameRecord> frames;
    Records<PlaceRecord> bones;
    int32 table[ENTITY_TABLE_SIZE];  // an entity's record plus 1, by its address
};
static StepRecords gSteps[2];
static int32 gStep;  // gSteps' last step's

static int32 *FindEntity(StepRecords &step, const CEntity *pEntity)
{
    uint32 slot = (uint32)(((u_native)pEntity >> 4) * 2654435761u) >> 8;
    for (;; slot++)
    {
        int32 *pSlot = &step.table[slot & (ENTITY_TABLE_SIZE - 1)];
        if (*pSlot == 0 || step.entities.items[*pSlot - 1].pEntity == pEntity)
            return pSlot;
    }
}

static bool AddFrames(StepRecords &step, int32 first, RwFrame *pFrame, int32 parent, bool bAllUsed)
{
    bool bAnyUsed = false;
    for (; pFrame; pFrame = pFrame->next)
    {
        const int32 index = step.frames.count - first;
        FrameRecord *pRecord = step.frames.Add(1);
        pRecord->pFrame = pFrame;
        pRecord->parent = parent;
        ReadPlace(&pRecord->to, &pFrame->modelling);
        pRecord->ltm = pFrame->ltm;
        bool bUsed = bAllUsed || !rwLinkListEmpty(&pFrame->objectList);
        if (pFrame->child && AddFrames(step, first, pFrame->child, index, bAllUsed))
            bUsed = true;
        step.frames.items[first + index].bUsed = bUsed;
        bAnyUsed = bAnyUsed || bUsed;
        if (parent < 0)
            break;
    }
    return bAnyUsed;
}

// how far an entity just come into view goes in a step, so it isn't a step ahead of the others in its first one
static CVector StepMovement(CEntity *pEntity)
{
    if (!pEntity->GetIsPhysical() || pEntity->GetIsStatic())
        return CVector(0.0f, 0.0f, 0.0f);
    CPhysical *pPhysical = (CPhysical *)pEntity;
    if (pEntity->GetIsTypePed() && ((CPed *)pEntity)->m_nPedFlags.bInVehicle && ((CPed *)pEntity)->m_pMyVehicle)
        pPhysical = (CPhysical *)((CPed *)pEntity)->m_pMyVehicle;
    return pPhysical->m_vecMoveSpeed * CTimer::GetTimeStep();
}

static void AddEntity(CEntity *pEntity, bool bCut)
{
    RwObject *pObject = pEntity->GetRwObject();
    if (!pObject)
        return;
    // the map stands still but for its trees, cranes and animated models
    if (!pEntity->GetIsPhysical() && !pEntity->m_nFlags.bHasPreRenderEffects && RwObjectGetType(pObject) != rpCLUMP)
        return;
    RwFrame *pRoot = (RwFrame *)rwObjectGetParent(pObject);
    if (!pRoot || RwFrameGetParent(pRoot))
        return;

    StepRecords &step = gSteps[gStep];
    StepRecords &before = gSteps[gStep ^ 1];
    int32 *pSlot = FindEntity(step, pEntity);
    if (*pSlot != 0 || step.entities.count >= ENTITY_TABLE_SIZE / 2)
        return;

    EntityRecord *pRecord = step.entities.Add(1);
    *pSlot = step.entities.count;
    memset(pRecord, 0, sizeof(*pRecord));
    pRecord->pEntity = pEntity;
    pRecord->pObject = pObject;

    RpHAnimHierarchy *pHierarchy = NULL;
    if (RwObjectGetType(pObject) == rpCLUMP && IsClumpSkinned((RpClump *)pObject))
        pHierarchy = GetAnimHierarchyFromSkinClump((RpClump *)pObject);
    const bool bBonesAreFrames = pHierarchy && (pHierarchy->flags & rpHANIMHIERARCHYNOMATRICES);

    RwFrameGetLTM(pRoot);  // brings the world matrices up to date
    pRecord->firstFrame = step.frames.count;
    AddFrames(step, pRecord->firstFrame, pRoot, -1, bBonesAreFrames);
    pRecord->numFrames = step.frames.count - pRecord->firstFrame;

    pRecord->firstBone = step.bones.count;
    if (pHierarchy && !bBonesAreFrames && !(pHierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES))
    {
        pRecord->pBones = RpHAnimHierarchyGetMatrixArray(pHierarchy);
        pRecord->numBones = pRecord->pBones ? pHierarchy->numNodes : 0;
        PlaceRecord *pBones = step.bones.Add(pRecord->numBones);
        for (int32 i = 0; i < pRecord->numBones; i++)
            ReadPlace(&pBones[i].to, &pRecord->pBones[i]);
    }

    if (pEntity->HasFullTransform())
        pRecord->pMats[0] = &pEntity->GetMatrix();
    if (pEntity->GetIsTypeVehicle() && (((CVehicle *)pEntity)->GetVehicleType() == VEHICLE_TYPE_BIKE ||
                                        ((CVehicle *)pEntity)->GetVehicleType() == VEHICLE_TYPE_BMX))
        pRecord->pMats[1] = &((CBike *)pEntity)->m_LeanMatrix;
    for (int32 i = 0; i < GAME_MATRICES; i++)
    {
        if (pRecord->pMats[i])
            ReadPlace(&pRecord->mats[i].to, *pRecord->pMats[i]);
    }

    // where it all was the step before
    FrameRecord *pFrames = step.frames.items + pRecord->firstFrame;
    PlaceRecord *pBones = step.bones.items + pRecord->firstBone;
    const int32 slotBefore = *FindEntity(before, pEntity);
    const EntityRecord *pBefore = slotBefore ? &before.entities.items[slotBefore - 1] : NULL;
    if (pBefore && (pBefore->pObject != pObject || pBefore->numFrames != pRecord->numFrames ||
                    pBefore->numBones != pRecord->numBones || pBefore->pMats[0] != pRecord->pMats[0]))
        pBefore = NULL;
    bool bJump = bCut;
    if (pBefore)
    {
        const float limit = JUMP_DIST * CMaths::Max(1.0f, (float)(gStepMs / STEP_MS));
        const Place &rootBefore = before.frames.items[pBefore->firstFrame].to;
        if ((pFrames[0].to.pos - rootBefore.pos).MagnitudeSqr() > limit * limit)
            bJump = true;
    }
    const CVector movement = pBefore || bJump ? CVector(0.0f, 0.0f, 0.0f) : StepMovement(pEntity);

    for (int32 i = 0; i < pRecord->numFrames; i++)
    {
        FrameRecord &frame = pFrames[i];
        frame.from = frame.to;
        if (pBefore && !bJump && before.frames.items[pBefore->firstFrame + i].pFrame == frame.pFrame)
            frame.from = before.frames.items[pBefore->firstFrame + i].to;
        else if (i == 0)
            frame.from.pos -= movement;
        frame.bMoved = !SamePlace(frame.from, frame.to);
        pRecord->bMoved = pRecord->bMoved || (frame.bMoved && frame.bUsed);
    }
    for (int32 i = 0; i < pRecord->numBones + GAME_MATRICES; i++)
    {
        const bool bBone = i < pRecord->numBones;
        PlaceRecord &place = bBone ? pBones[i] : pRecord->mats[i - pRecord->numBones];
        if (!bBone && !pRecord->pMats[i - pRecord->numBones])
            continue;
        place.from = place.to;
        if (pBefore && !bJump)
            place.from = bBone ? before.bones.items[pBefore->firstBone + i].to : pBefore->mats[i - pRecord->numBones].to;
        else
            place.from.pos -= movement;
        place.bMoved = !SamePlace(place.from, place.to);
        pRecord->bMoved = pRecord->bMoved || place.bMoved;
    }
}

static void MoveEntities(float alpha)
{
    StepRecords &step = gSteps[gStep];
    Place place;
    for (int32 e = 0; e < step.entities.count; e++)
    {
        const EntityRecord &entity = step.entities.items[e];
        if (!entity.bMoved)
            continue;
        FrameRecord *pFrames = step.frames.items + entity.firstFrame;
        for (int32 i = 0; i < entity.numFrames; i++)
        {
            const FrameRecord &frame = pFrames[i];
            if (!frame.bUsed)
                continue;
            RwMatrix &modelling = frame.pFrame->modelling;
            if (frame.bMoved)
            {
                PlaceBetween(&place, frame.from, frame.to, alpha);
                WritePlace(&modelling, place);
                rwMatrixSetFlags(&modelling, rwMatrixGetFlags(&modelling) & ~rwMATRIXINTERNALIDENTITY);
            }
            if (frame.parent < 0)
                frame.pFrame->ltm = modelling;
            else
                RwMatrixMultiply(&frame.pFrame->ltm, &modelling, &pFrames[frame.parent].pFrame->ltm);
        }
        const PlaceRecord *pBones = step.bones.items + entity.firstBone;
        for (int32 i = 0; i < entity.numBones; i++)
        {
            if (pBones[i].bMoved)
            {
                PlaceBetween(&place, pBones[i].from, pBones[i].to, alpha);
                WritePlace(&entity.pBones[i], place);
            }
        }
        for (int32 i = 0; i < GAME_MATRICES; i++)
        {
            if (entity.mats[i].bMoved)
            {
                PlaceBetween(&place, entity.mats[i].from, entity.mats[i].to, alpha);
                WritePlace(entity.pMats[i], place);
            }
        }
    }
}

static void PutEntitiesBack()
{
    StepRecords &step = gSteps[gStep];
    for (int32 e = 0; e < step.entities.count; e++)
    {
        const EntityRecord &entity = step.entities.items[e];
        if (!entity.bMoved)
            continue;
        const FrameRecord *pFrames = step.frames.items + entity.firstFrame;
        for (int32 i = 0; i < entity.numFrames; i++)
        {
            if (!pFrames[i].bUsed)
                continue;
            if (pFrames[i].bMoved)
                WritePlace(&pFrames[i].pFrame->modelling, pFrames[i].to);
            pFrames[i].pFrame->ltm = pFrames[i].ltm;
        }
        const PlaceRecord *pBones = step.bones.items + entity.firstBone;
        for (int32 i = 0; i < entity.numBones; i++)
        {
            if (pBones[i].bMoved)
                WritePlace(&entity.pBones[i], pBones[i].to);
        }
        for (int32 i = 0; i < GAME_MATRICES; i++)
        {
            if (entity.mats[i].bMoved)
                WritePlace(entity.pMats[i], entity.mats[i].to);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Points: the effects' places. Each is known from step to step by its place in the arrays below, which are walked in the
// same order every step, and is the same one while its key is

struct PointRecord
{
    CVector *pPoint;
    u_native key;  // 0: nothing there
    bool bMoved;
    CVector from, to;
};
static Records<PointRecord> gPoints;
static int32 gPoint;
static bool gPointsCut;

static void AddPoint(CVector *pPoint, u_native key, float maxDist)
{
    if (gPoint == gPoints.count)
        memset(gPoints.Add(1), 0, sizeof(PointRecord));
    PointRecord &point = gPoints.items[gPoint++];
    const bool bSame = key != 0 && point.key == key && !gPointsCut;
    const CVector before = point.to;
    point.pPoint = pPoint;
    point.key = key;
    if (key == 0)
    {
        point.bMoved = false;
        return;
    }
    point.to = *pPoint;
    point.from = bSame && (point.to - before).MagnitudeSqr() < maxDist * maxDist ? before : point.to;
    point.bMoved = point.from != point.to;
}

// a small thing's matrix: straight between the steps' axes is near enough to its turn
static void AddPointsOfMatrix(CVector *pRight, CVector *pForward, CVector *pUp, CVector *pPos, u_native key,
                              float maxDist)
{
    AddPoint(pRight, key, 1.0f);
    AddPoint(pForward, key, 1.0f);
    AddPoint(pUp, key, 1.0f);
    AddPoint(pPos, key, maxDist);
}

static void AddPointsOfMatrix(CMatrix &mat, u_native key, float maxDist)
{
    AddPointsOfMatrix(&mat.GetRight(), &mat.GetForward(), &mat.GetUp(), &mat.GetTranslate(), key, maxDist);
}

// The shadows and lights an entity's PreRender stores have no name of their own and come in the order the entities are
// drawn in: each is known by its entity and its number among that entity's
#define MAX_STORED 64
struct StoredPoints
{
    int32 count;
    CEntity *owners[MAX_STORED];
    int32 numbers[MAX_STORED];
    CVector *pPoints[MAX_STORED];
    CVector from[MAX_STORED], to[MAX_STORED];
};
enum
{
    STORED_SHADOWS,
    STORED_BRIGHT_LIGHTS,
    STORED_POINT_LIGHTS,
    NUM_STORED,
};
static StoredPoints gStored[NUM_STORED];

static void AddStoredPoints(StoredPoints &stored, const StoredPoints &before, bool bCut)
{
    for (int32 i = 0; i < stored.count; i++)
    {
        stored.to[i] = stored.from[i] = *stored.pPoints[i];
        stored.numbers[i] = 0;
        for (int32 j = i - 1; j >= 0; j--)
        {
            if (stored.owners[j] == stored.owners[i])
            {
                stored.numbers[i] = stored.numbers[j] + 1;
                break;
            }
        }
        if (stored.owners[i] == NULL || bCut)
            continue;
        for (int32 j = 0; j < before.count; j++)
        {
            if (before.owners[j] == stored.owners[i] && before.numbers[j] == stored.numbers[i])
            {
                if ((before.to[j] - stored.to[i]).MagnitudeSqr() < JUMP_DIST * JUMP_DIST)
                    stored.from[i] = before.to[j];
                break;
            }
        }
    }
}


static u_native gArrowKeys[MAX_NUM_3DMARKERS];  // 0: not the arrow of a blip
static CVector gArrowPlaces[MAX_NUM_3DMARKERS];

static void AddEffects(bool bCut)
{
    gPoint = 0;
    gPointsCut = bCut;

    for (int32 i = 0; i < MAX_NUM_CORONAS; i++)
        AddPoint(&CCoronas::aCoronas[i].Coordinates, CCoronas::aCoronas[i].Identifier, JUMP_DIST);

    // the arrow over a target hangs over the target's place in the picture: its own place is from when it was last
    // drawn, some part of a step before
    for (int32 i = 0; i < MAX_NUM_3DMARKERS; i++)
    {
        C3dMarker &marker = C3dMarkers::m_aMarkerArray[i];
        const u_native key = marker.m_bIsActive ? marker.m_nIdentifier : 0;
        const bool bArrow =
            key != 0 && marker.m_nType == MARKER3D_CONE && CRadar::GetArrowPlace(key, &gArrowPlaces[i]);
        gArrowKeys[i] = bArrow ? key : 0;
        AddPoint(&gArrowPlaces[i], gArrowKeys[i], JUMP_DIST);
        AddPointsOfMatrix(marker.m_mat, bArrow ? 0 : key, JUMP_DIST);
    }

    for (int32 i = 0; i < MAX_NUM_MOTIONBLUR_STREAKS; i++)
    {
        CRegisteredMotionBlurStreak &streak = CMotionBlurStreaks::aStreaks[i];
        for (int32 j = 0; j < MOTIONBLUR_STREAK_POINTS; j++)
        {
            const u_native key = streak.bThisOneUsed[j] ? streak.ID : 0;
            AddPoint(&streak.FirstPoints[j], key, JUMP_DIST);
            AddPoint(&streak.SecondPoints[j], key, JUMP_DIST);
        }
    }

    for (int32 i = 0; i < NUM_CROSSHAIRS; i++)
        AddPoint(&gCrossHair[i].m_vecTargetPos, gCrossHair[i].m_bRender ? gCrossHair[i].m_type + 1 : 0, JUMP_DIST);

    for (int32 i = 0; i < MAX_HELI_SEARCHLIGHTS; i++)
    {
        const u_native key = i < (int32)CHeli::NumberOfSearchLights ? CHeli::HeliSearchLights[i].UniqueID + 1 : 0;
        AddPoint(&CHeli::HeliSearchLights[i].vecSourcePosition, key, JUMP_DIST);
        AddPoint(&CHeli::HeliSearchLights[i].vecTargetPosition, key, JUMP_DIST);
    }

    for (int32 i = 0; i < MAX_NUM_BIRDS; i++)
        AddPoint(&CBirds::aBirds[i].Coors, CBirds::aBirds[i].bActive ? 1 : 0, 3.0f);

    for (int32 i = 0; i < MAX_ROPES; i++)
    {
        const u_native key = CRopes::aRopes[i].RopeType != ROPETYPE_NONE ? CRopes::aRopes[i].ID : 0;
        for (int32 j = 0; j < ROPE_NUM_POINTS; j++)
            AddPoint(&CRopes::aRopes[i].aCoors[j], key, JUMP_DIST);
    }

    for (int32 i = 0; i < NUM_WATERCANNONS; i++)
    {
        CWaterCannon &cannon = CWaterCannons::aCannons[i];
        for (int32 j = 0; j < NUM_WATERCANNON_POINTS; j++)
            AddPoint(&cannon.aPoints[j], cannon.aPointsUsed[j] ? cannon.ID : 0, 3.0f);
    }

    for (int32 i = 0; i < NUM_GLASS_PANES; i++)
    {
        CFallingGlassPane &pane = CGlass::aGlassPanes[i];
        AddPointsOfMatrix(pane.Matrix, pane.Active ? pane.TimeOfActivation + 1 : 0, 3.0f);
    }

    // an object's pieces: their number changes from object to object, so they're the last
    for (int32 i = 0; i < MAX_BREAK_OBJECTS; i++)
    {
        BreakObject_c *pObject = g_breakMan.GetObject(i);
        for (int32 j = 0; j < pObject->GetNumGroups(); j++)
        {
            RwMatrix &mat = pObject->GetGroup(j)->m_mat;
            AddPointsOfMatrix((CVector *)&mat.right, (CVector *)&mat.up, (CVector *)&mat.at, (CVector *)&mat.pos,
                              (u_native)pObject->GetGroup(j), 3.0f);
        }
    }
    gPoints.count = gPoint;

    StoredPoints before = gStored[STORED_SHADOWS];
    StoredPoints *pStored = &gStored[STORED_SHADOWS];
    pStored->count = CMaths::Min((int32)CShadows::ShadowsStoredToBeRendered, (int32)MAX_STORED);
    for (int32 i = 0; i < pStored->count; i++)
    {
        pStored->owners[i] = CShadows::apStoredShadowOwners[i];
        pStored->pPoints[i] = &CShadows::asShadowsStored[i].Coors;
    }
    AddStoredPoints(*pStored, before, bCut);

    pStored = &gStored[STORED_BRIGHT_LIGHTS];
    before = *pStored;
    pStored->count = CMaths::Min((int32)CBrightLights::NumBrightLights, (int32)MAX_STORED);
    for (int32 i = 0; i < pStored->count; i++)
    {
        pStored->owners[i] = CBrightLights::apOwners[i];
        pStored->pPoints[i] = &CBrightLights::aBrightLights[i].Coors;
    }
    AddStoredPoints(*pStored, before, bCut);

    pStored = &gStored[STORED_POINT_LIGHTS];
    before = *pStored;
    pStored->count = CMaths::Min((int32)CPointLights::NumLights, (int32)MAX_STORED);
    for (int32 i = 0; i < pStored->count; i++)
    {
        pStored->owners[i] = CPointLights::apOwners[i];
        pStored->pPoints[i] = &CPointLights::aLights[i].Coors;
    }
    AddStoredPoints(*pStored, before, bCut);
}

static void MoveEffects(float alpha)
{
    for (int32 i = 0; i < gPoints.count; i++)
    {
        PointRecord &point = gPoints.items[i];
        if (point.bMoved)
            *point.pPoint = Between(point.from, point.to, alpha);
    }
    for (int32 i = 0; i < MAX_NUM_3DMARKERS; i++)
    {
        // drawing the step's other pictures may have given the marker away
        C3dMarker &marker = C3dMarkers::m_aMarkerArray[i];
        if (gArrowKeys[i] != 0 && marker.m_nIdentifier == gArrowKeys[i] && marker.m_nType == MARKER3D_CONE)
            marker.HangOver(gArrowPlaces[i], CFrameSteps::GetPictureDelay());
    }
    for (int32 s = 0; s < NUM_STORED; s++)
    {
        for (int32 i = 0; i < gStored[s].count; i++)
            *gStored[s].pPoints[i] = Between(gStored[s].from[i], gStored[s].to[i], alpha);
    }
}

static void PutEffectsBack()
{
    for (int32 i = 0; i < gPoints.count; i++)
    {
        PointRecord &point = gPoints.items[i];
        if (point.bMoved)
            *point.pPoint = point.to;
    }
    for (int32 s = 0; s < NUM_STORED; s++)
    {
        for (int32 i = 0; i < gStored[s].count; i++)
            *gStored[s].pPoints[i] = gStored[s].to[i];
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The camera

struct View
{
    Place place;
    float fov;
};
static View gViewFrom, gViewTo;
static CVector gViewMovement;  // the step before's
static float gViewTurn = 1.0f;

static void ReadView(View *pView)
{
    ReadPlace(&pView->place, TheCamera.GetMatrix());
    pView->fov = CDraw::GetFOV();
}

// whether the camera went somewhere else in this step, and didn't move there
static bool IsCameraCut(const View &from, const View &to)
{
    const float dist = (to.place.pos - from.place.pos).Magnitude();
    const float turn = DotProduct(from.place.axis[1], to.place.axis[1]);
    const float scale = CMaths::Max(1.0f, (float)(gStepMs / STEP_MS));
    if (dist > CAMERA_JUMP_DIST * scale || fabsf(to.fov - from.fov) > 15.0f)
        return true;
    if (TheCamera.m_bJust_Switched)
        return dist > 1.0f || turn < 0.97f;
    // a cutscene's cuts are in its camera path: sudden against the step before
    if (CCutsceneMgr::IsCutsceneRunning())
        return dist > 1.0f + 4.0f * gViewMovement.Magnitude() || (turn < 0.97f && gViewTurn > 0.995f);
    return false;
}

static void SetView(const View &view)
{
    WritePlace(&TheCamera.GetMatrix(), view.place);
    CDraw::SetFOV(view.fov);
    TheCamera.CopyCameraMatrixToRWCam(true);
    TheCamera.CalculateDerivedValues(false, true);
}

// ---------------------------------------------------------------------------------------------------------------------
// What drawing a scene uses up, for the next picture of the same step

static struct
{
    UInt16 shadows, pickupMessages;
    Int32 brightLights, shinyTexts;
    float speedFx;
    bool speedFxFlag;
    bool markersUsed[MAX_NUM_3DMARKERS], markersActive[MAX_NUM_3DMARKERS];
} gKept;

static void KeepQueues()
{
    gKept.shadows = CShadows::ShadowsStoredToBeRendered;
    gKept.pickupMessages = CPickups::NumMessages;
    gKept.brightLights = CBrightLights::NumBrightLights;
    gKept.shinyTexts = CShinyTexts::NumShinyTexts;
    gKept.speedFx = CPostEffects::m_fSpeedFXManualSpeedCurrentFrame;
    gKept.speedFxFlag = CPostEffects::m_bSpeedFXUserFlagCurrentFrame;
    for (int32 i = 0; i < MAX_NUM_3DMARKERS; i++)
    {
        gKept.markersUsed[i] = C3dMarkers::m_aMarkerArray[i].m_bIsUsed;
        gKept.markersActive[i] = C3dMarkers::m_aMarkerArray[i].m_bIsActive;
    }
    CVisibilityPlugins::KeepAlphaLists();
}

static void RestoreQueues()
{
    CShadows::ShadowsStoredToBeRendered = gKept.shadows;
    CPickups::NumMessages = gKept.pickupMessages;
    CBrightLights::NumBrightLights = gKept.brightLights;
    CShinyTexts::NumShinyTexts = gKept.shinyTexts;
    CPostEffects::m_fSpeedFXManualSpeedCurrentFrame = gKept.speedFx;
    CPostEffects::m_bSpeedFXUserFlagCurrentFrame = gKept.speedFxFlag;
    for (int32 i = 0; i < MAX_NUM_3DMARKERS; i++)
    {
        // the checkpoints place theirs while a picture is drawn, for the next one: those are active already
        if (gKept.markersActive[i])
        {
            C3dMarkers::m_aMarkerArray[i].m_bIsUsed = gKept.markersUsed[i];
            C3dMarkers::m_aMarkerArray[i].m_bIsActive = true;
        }
    }
    CVisibilityPlugins::RestoreAlphaLists();
}

// ---------------------------------------------------------------------------------------------------------------------

void CFrameSteps::Reset()
{
    gHasStep = gHasPrevious = gBetween = false;
    gDelayMs = 0.0;
    gAlpha = 1.0f;
    ms_bScene = ms_bRepeat = false;
    ms_pStoringEntity = NULL;
    ms_fPictureDelay = 0.0f;
    ms_fScanWidth = 1.0f;
    CCamera::ms_bTestLastView = false;
}

bool CFrameSteps::BeginFrame()
{
    // without the pictures between: a limit of 30 or less, and where the game stands still or takes its photo. Every
    // picture has its step then, as PC's
    const int32 limit = GetFrameLimit();
    const bool bBetween = gHasStep && (limit <= 0 || limit > STEPS_PER_SECOND) && TIMER_NOT_PAUSED &&
                          !FrontEndMenuManager.m_field5c && !CSpecialFX::bSnapShotActive &&
                          CTimer::GetTimeScale() > 0.0f;
    const double sinceStep = CTimer::GetMillisecondsSinceUpdate();
    const double sinceLastPicture = CMaths::Max(0.0f, (float)(sinceStep - gSinceStepMs));

    ms_bRepeat = false;
    if (!bBetween)
    {
        gBetween = gHasPrevious = false;
        gDelayMs = 0.0;
        gHasStep = true;
        gStepMs = STEP_MS;
        gSinceStepMs = 0.0;
        gAlpha = 1.0f;
        ms_fPictureDelay = 0.0f;
        CTimer::Update();
        return true;
    }
    if (!gBetween)
    {
        gBetween = true;
        gDelayMs = gSlow ? 0.0 : STEP_MS;
    }

    // The game can't be let run several steps for a picture: a machine that needs more than a step's time for a step and
    // a picture would fall further behind with each. It gets PC's way instead, a step as long as the picture took
    gAverageMs += (CMaths::Min((float)sinceLastPicture, 100.0f) - gAverageMs) * 0.1;
    if (gAverageMs > STEP_MS * SLOW_FROM)
        gSlow = true;
    else if (gAverageMs < STEP_MS * SLOW_UNTIL)
        gSlow = false;

    // The pictures are a step behind the game, so that there's always a step ahead of them to go to; with a step in every
    // picture there's no need to. Gone to little by little, so that it can't be seen
    const double delay = gSlow ? 0.0 : STEP_MS;
    const double change = sinceLastPicture * DELAY_CHANGE;
    if (gDelayMs < delay)
        gDelayMs = gDelayMs + change < delay ? gDelayMs + change : delay;
    else if (gDelayMs > delay)
        gDelayMs = gDelayMs - change > delay ? gDelayMs - change : delay;

    // A step once the picture is past the last one: of 1/30 s, or of all the time there's been, without the full delay
    // or after a hitch of two steps
    const bool bStep = sinceStep >= gDelayMs;
    if (!bStep)
        gSinceStepMs = sinceStep;
    else if (gDelayMs < STEP_MS || sinceStep >= 2.0 * STEP_MS)
    {
        CTimer::Update();
        gStepMs = CMaths::Max((float)sinceStep, 1.0f);
        gSinceStepMs = 0.0;
    }
    else
    {
        CTimer::Update(STEP_MS);
        gStepMs = STEP_MS;
        gSinceStepMs = sinceStep - STEP_MS;
    }

    const double behind = gDelayMs - gSinceStepMs;
    gAlpha = CMaths::Max(0.0f, CMaths::Min(1.0f, (float)(1.0 - behind / gStepMs)));
    ms_bRepeat = !bStep && gDrawn;
    return bStep;
}

void CFrameSteps::BeginScene()
{
    ms_fScanWidth = 1.0f;
    CCamera::ms_bTestLastView = false;
    if (!gBetween || !gHasPrevious || (gSlow && gDelayMs == 0.0))
        return;

    View view;
    ReadView(&view);
    if (IsCameraCut(gViewTo, view))
        return;
    // the sectors are scanned in a triangle from the camera: widened by the turn it covers the last view's too
    const float turn = CMaths::Min(1.0f, DotProduct(gViewTo.place.axis[1], view.place.axis[1]));
    const float half = atanf(tanf(view.fov * (PI / 360.0f)) * CDraw::GetWideScreenScale());
    const float wide = CMaths::Min(1.4f, half + acosf(turn));
    ms_fScanWidth = CMaths::Max(1.0f, tanf(wide) / tanf(half));
    // the inverse of the camera's matrix, whose axes are at right angles and of length 1
    CMatrix last;
    WritePlace(&last, gViewTo.place);
    CCamera::ms_matLastInverse = Invert(last);
    CCamera::ms_bTestLastView = true;
}

void CFrameSteps::EndStep(bool bScene)
{
    ms_pStoringEntity = NULL;
    ms_bScene = bScene;
    ms_fScanWidth = 1.0f;
    CCamera::ms_bTestLastView = false;
    gDrawn = false;
    if (!bScene)
    {
        gHasPrevious = false;
        return;
    }
    if (!gBetween || (gSlow && gDelayMs == 0.0))
    {
        // nothing is drawn between these steps
        gHasPrevious = false;
        return;
    }

    View view;
    ReadView(&view);
    const bool bCut = !gHasPrevious || IsCameraCut(gViewTo, view);
    gViewFrom = bCut ? view : gViewTo;
    gViewMovement = view.place.pos - gViewFrom.place.pos;
    gViewTurn = DotProduct(view.place.axis[1], gViewFrom.place.axis[1]);
    gViewTo = view;

    gStep ^= 1;
    StepRecords &step = gSteps[gStep];
    step.entities.count = step.frames.count = step.bones.count = 0;
    memset(step.table, 0, sizeof(step.table));
    if (!gHasPrevious)
    {
        gSteps[gStep ^ 1].entities.count = 0;
        memset(gSteps[gStep ^ 1].table, 0, sizeof(step.table));
    }
    CRenderer::ForAllVisibleEntities(AddEntity, bCut);
    AddEffects(bCut);
    KeepQueues();
    gHasPrevious = true;
}

CFrameSteps::CPicture::CPicture()
{
    m_bActive = gBetween && ms_bScene && gHasPrevious;
    if (!m_bActive)
    {
        CTimer::SkipPicture();
        gDrawn = true;
        return;
    }
    if (gDrawn)
        RestoreQueues();
    gDrawn = true;

    CTimer::BeginPicture(gSinceStepMs);
    ms_fPictureDelay = (float)((1.0f - gAlpha) * gStepMs * 0.001) * CTimer::GetTimeScale();

    View view;
    PlaceBetween(&view.place, gViewFrom.place, gViewTo.place, gAlpha);
    view.fov = gViewFrom.fov + (gViewTo.fov - gViewFrom.fov) * gAlpha;
    SetView(view);
    // the last picture's place, which the rain's and other particles' trails are measured from
    const float share = (float)(CTimer::GetTimeStepInSeconds() * 1000.0 / (gStepMs * CTimer::GetTimeScale()));
    TheCamera.GetOldMatrix().GetTranslate() =
        view.place.pos - (gViewTo.place.pos - gViewFrom.place.pos) * CMaths::Min(1.0f, share);
    CMirrors::FollowCamera();
    // the step has marked the water its own view sees
    CWaterLevel::ScanThroughBlocks();

    MoveEntities(gAlpha);
    MoveEffects(gAlpha);
}

CFrameSteps::CPicture::~CPicture()
{
    if (!m_bActive)
        return;
    PutEffectsBack();
    PutEntitiesBack();
    SetView(gViewTo);
    ms_fPictureDelay = 0.0f;
    CTimer::EndPicture();
}
