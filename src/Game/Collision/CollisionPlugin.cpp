#include <rwcore.h>
#include <rpworld.h>
#include "CollisionPlugin.h"
#ifdef GTASA_LIBRW_RECORDS
#include "game_input.h"
#endif
#include "ColModel.h"
#include "../Core/FileLoader.h"
#include "../ModelInfo/ClumpModelInfo.h"
#include "../RwStuff/MemoryMgr.h"
// the original's file works out Camera.h and handlingMgr.h's constants at startup (849390-849430, #383)
#include "../Vehicles/handlingMgr.h"

// PC_Scratch
#include "../win/osw.h"

// the plugin's RenderWare ID: Rockstar's vendor ID (0x253F2) and plugin 0xFA; name ours, not the original's (unconfirmed)
#define rwID_COLLISIONPLUGIN 0x253F2FA

// what RpClumpRegisterPlugin returns, which Android doesn't keep
// in the reverse of the original's .bss order, as the precompiled header lays out the last defined first
static CClumpModelInfo *gpCollisionModelInfo;
static int32 gPluginOffset;

void *ClumpCollisionConstructor(void *pClump, RwInt32 offset, RwInt32 size)
{
    return pClump;
}

void *ClumpCollisionCopyConstructor(void *pDestClump, const void *pSrcClump, RwInt32 offset, RwInt32 size)
{
    return pDestClump;
}

void *ClumpCollisionDestructor(void *pClump, RwInt32 offset, RwInt32 size)
{
    return pClump;
}

// the header's name and ID bytes, which its `size` counts besides the model's
#define COL_TAG_NAME_SIZE 24  // real name unknown

// The numbers left bare in this file (#4452): ColTag's four-character tag, and the first version's model at
// PC_Scratch[8], just past the header's 32 bytes (sizeof(ColTag), counted in PC_Scratch's ints)

// the record's header: a four-character tag, the size of what follows and the model's name and ID, as libGTASA's DWARF
// declares it here (CollisionPlugin.cpp:66-70)
typedef struct
{
    char tag[4];
    int32 size;
    char name[COL_TAG_NAME_SIZE];
} ColTag;

// the record's version, as libGTASA's DWARF declares it here (CollisionPlugin.cpp:78, just ahead of
// ClumpCollisionStreamRead at 93; its own numbering, one up from FileLoader.cpp's COLLTYPE1-4)
enum
{
    COLLTYPE0,
    COLLTYPE1,
    COLLTYPE2,
    COLLTYPE3,
};

static RwStream *ClumpCollisionStreamRead(RwStream *pStream, RwInt32 len, void *pData, RwInt32 offset, RwInt32 size)
{
#ifdef GTASA_LIBRW_RECORDS
    // Keep the destination stable across nested reads. The model loader
    // needs an aligned, mutable source only for the duration of this call.
    CClumpModelInfo *owner = gpCollisionModelInfo;
    LibrwGameInput input;
    if (!owner || !input.read(pStream, len, LIBRW_COLLISION)) return NULL;
    const uint32 bytes = input.record.collision.bytes;
    uint8 *model = (uint8 *)RwMalloc(bytes, rwMEMHINTDUR_FUNCTION);
    if (!model) return NULL;
    memcpy(model, input.record.collision.model, bytes);
    CColModel *pColModel = new CColModel;
    if (input.record.collision.version == 3)
        CFileLoader::LoadCollisionModelVer3(model, bytes, *pColModel, NULL);
    else if (input.record.collision.version == 2)
        CFileLoader::LoadCollisionModelVer2(model, bytes, *pColModel, NULL);
    else
        CFileLoader::LoadCollisionModel(model, *pColModel, NULL);
    RwFree(model);
#else
    CMemoryMgr::LockScratchPad();

    uint8 *pBuffer = (uint8 *)PC_Scratch;
    RwStreamRead(pStream, pBuffer, len);

    CColModel *pColModel = new CColModel;

    // the header: a four-character tag (read as a little-endian word), the size of what follows, the model's name
    // (22 bytes) and ID (2), then the model from PC_Scratch[8] on. The tag gives the record's version first, 0 for
    // none, as LoadCollisionFile's iCollType does, and without one the whole buffer goes to the first version's loader
    int32 iCollType;
    ColTag *pColTag = (ColTag *)pBuffer;
    switch (PC_Scratch[0])
    {
    case COL_FILE_TAG_COLL:
        iCollType = COLLTYPE1;
        break;
    case COL_FILE_TAG_COL2:
        iCollType = COLLTYPE2;
        break;
    case COL_FILE_TAG_COL3:
        iCollType = COLLTYPE3;
        break;
    default:
        iCollType = COLLTYPE0;
        break;
    }

    // libGTASA passes the second and third versions `pBuffer, pColTag->size - 24` (the `size` and `-` columns 57 and
    // 62 of 148 and 156), so pBuffer is past the header by then; the line of this step has no row of its own
    pBuffer += sizeof(ColTag);
    switch (iCollType)
    {
    case COLLTYPE1:
        CFileLoader::LoadCollisionModel((uint8 *)&PC_Scratch[8], *pColModel, NULL);
        break;
    case COLLTYPE2:
        CFileLoader::LoadCollisionModelVer2(pBuffer, pColTag->size - COL_TAG_NAME_SIZE, *pColModel, NULL);
        break;
    case COLLTYPE3:
        CFileLoader::LoadCollisionModelVer3(pBuffer, pColTag->size - COL_TAG_NAME_SIZE, *pColModel, NULL);
        break;
    default:
        CFileLoader::LoadCollisionModel((uint8 *)PC_Scratch, *pColModel, NULL);
        break;
    }

    CClumpModelInfo *owner = gpCollisionModelInfo;
#endif
    pColModel->MakeMultipleAlloc();

    owner->SetColModel(pColModel, true);
    owner->SetCollisionWasStreamedWithModel(true);

#ifndef GTASA_LIBRW_RECORDS
    CMemoryMgr::ReleaseScratchPad();
#endif

    return pStream;
}

static RwStream *ClumpCollisionStreamWrite(RwStream *pStream, RwInt32 len, const void *pData,
                                           RwInt32 offset, RwInt32 size)
{
    return pStream;
}

static int32 ClumpCollisionStreamGetSize(const void *pData, RwInt32 offset, RwInt32 size)
{
    return -1;
}

bool CCollisionPlugin::PluginAttach()
{
    gPluginOffset = RpClumpRegisterPlugin(0, rwID_COLLISIONPLUGIN, ClumpCollisionConstructor, ClumpCollisionDestructor,
                                       ClumpCollisionCopyConstructor);

    RpClumpRegisterPluginStream(rwID_COLLISIONPLUGIN, ClumpCollisionStreamRead, ClumpCollisionStreamWrite,
                                ClumpCollisionStreamGetSize);

    return true;
}

void CCollisionPlugin::SetModelInfo(CClumpModelInfo *pModelInfo)
{
    gpCollisionModelInfo = pModelInfo;
}
