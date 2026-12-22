#include "framelist_abi.h"
#include "registry.h"
#include <stdint.h>
#include <string.h>
#include <limits.h>

#define ABI __attribute__((visibility("default")))
#define RECORD_BYTES 56u
static LibrwFrameImport importer;
static RwBool active, update = TRUE;

void LibrwFrameListsOpen(LibrwFrameImport import)
{
    importer = import;
    active = TRUE;
}
void LibrwFrameListsClose(void)
{
    importer = NULL;
    active = FALSE;
    update = TRUE;
}
ABI RwInt32 RwFrameSetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack callback)
{
    return _rwPluginRegistryAddPlgnStrmlwysCB(LibrwRwFrameRegistry(), id, callback);
}
ABI void RwFrameListSetAutoUpdate(RwBool value) { update = value; }
/* Both passes use the stream order: sibling chain before descendants. The
 * initial root is handled separately so its siblings cannot enter this list. */
static RwBool collect(RwFrame *node, RwFrame **out, size_t *count)
{
    if (!node) return TRUE;
    if (*count == INT_MAX) return FALSE;
    if (out) out[*count] = node;
    ++*count;
    return collect(node->next, out, count) && collect(node->child, out, count);
}
ABI rwFrameList *_rwFrameListInitialize(rwFrameList *list, RwFrame *root)
{
    size_t n = root ? 1 : 0, used = n;
    if (!list || !active ||
        (root && !collect(root->child, NULL, &n)) || n > SIZE_MAX / sizeof(RwFrame *)) return NULL;
    RwFrame **frames = n ? RwMalloc(n * sizeof(*frames), rwMEMHINTDUR_GLOBAL | rwID_FRAMELIST) : NULL;
    if (n && !frames) return NULL;
    if (root) {
        frames[0] = root;
        collect(root->child, frames, &used);
    }
    list->frames = frames;
    list->numFrames = (RwInt32)n;
    return list;
}
ABI rwFrameList *_rwFrameListDeinitialize(rwFrameList *list)
{
    if (!list) return NULL;
    if (list->frames && !active) return NULL;
    if (list->frames) RwFree(list->frames);
    list->frames = NULL;
    list->numFrames = 0;
    return list;
}
ABI RwBool _rwFrameListFindFrame(const rwFrameList *list, const RwFrame *frame, RwInt32 *index)
{
    if (!list || !index) return FALSE;
    for (RwInt32 i = 0; i < list->numFrames; ++i)
        if (list->frames[i] == frame) { *index = i; return TRUE; }
    return FALSE;
}
/* Decode words explicitly rather than depending on host endianness, padding,
 * or a native library's stream cursor. Floats in this format are IEEE binary32. */
static RwUInt32 word(const unsigned char *p)
{
    return (RwUInt32)p[0] | (RwUInt32)p[1] << 8 | (RwUInt32)p[2] << 16 | (RwUInt32)p[3] << 24;
}
static void put(unsigned char *p, RwUInt32 value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (unsigned char)(value >> (i * 8));
}
static void vectors(RwMatrix *matrix, unsigned char *bytes, RwBool decode)
{
    RwV3d *v[4] = {&matrix->right, &matrix->up, &matrix->at, &matrix->pos};
    for (unsigned i = 0; i < 4; ++i) {
        RwReal *component[3] = {&v[i]->x, &v[i]->y, &v[i]->z};
        for (unsigned j = 0; j < 3; ++j) {
            unsigned char *p = bytes + 12 * i + 4 * j;
            RwUInt32 bits;
            float f;
            if (decode) { bits = word(p); memcpy(&f, &bits, 4); *component[j] = f; }
            else { f = (float)*component[j]; memcpy(&bits, &f, 4); put(p, bits); }
        }
    }
}
static RwReal dot(const RwV3d *a, const RwV3d *b)
{
    return a->x*b->x + a->y*b->y + a->z*b->z;
}
static void classify(RwMatrix *m)
{
    RwV3d cross = {m->right.y*m->up.z - m->right.z*m->up.y,
                   m->right.z*m->up.x - m->right.x*m->up.z,
                   m->right.x*m->up.y - m->right.y*m->up.x};
    RwV3d lengths = {dot(&m->right,&m->right)-1,
                     dot(&m->up,&m->up)-1, dot(&m->at,&m->at)-1};
    RwV3d angles = {dot(&m->up,&m->at), dot(&m->at,&m->right), dot(&m->up,&m->right)};
    RwBool orthogonal = dot(&lengths,&lengths) <= 0.01f &&
        dot(&angles,&angles) <= 0.01f && dot(&cross,&m->at) >= 0.99f;
    m->flags &= ~rwMATRIXINTERNALIDENTITY;
    if (!orthogonal) m->flags &= ~rwMATRIXTYPEMASK;
}
static rwFrameList *discard(rwFrameList *list, RwInt32 count)
{
    /* Parents precede children, so reverse destruction never inspects a freed
     * descendant, including when the input describes multiple independent roots. */
    while (count) {
        RwFrame *frame = list->frames[--count];
        if (!frame->object.parent) RwFrameDestroyHierarchy(frame);
    }
    _rwFrameListDeinitialize(list);
    return NULL;
}
ABI rwFrameList *_rwFrameListStreamRead(RwStream *stream, rwFrameList *list)
{
    RwUInt32 size, version;
    unsigned char bytes[RECORD_BYTES];
    if (!active || !list || !stream) return NULL;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &size, &version) ||
        version < rwLIBRARYBASEVERSION || version > rwLIBRARYCURRENTVERSION || size < 4 ||
        RwStreamRead(stream, bytes, 4) != 4) return NULL;
    RwUInt32 n = word(bytes);
    /* Exact sizing also prevents a trailing STRUCT payload becoming EXTENSION. */
    if (!n || n > INT_MAX || n > (UINT32_MAX-4)/RECORD_BYTES ||
        size != 4 + n*RECORD_BYTES || (uint64_t)n*sizeof(RwFrame *) > SIZE_MAX) return NULL;
    RwFrame **frames = RwMalloc((size_t)n*sizeof(*frames), rwMEMHINTDUR_EVENT | rwID_FRAMELIST);
    if (!frames) return NULL;
    *list = (rwFrameList){.frames = frames, .numFrames = (RwInt32)n};
    for (RwUInt32 i = 0; i < n; ++i) {
        RwUInt32 record[RECORD_BYTES / 4];
        int imported = importer ? importer(stream, record, RECORD_BYTES) : 0;
        if (imported < 0) return discard(list, i);
        if (imported) {
            for (unsigned j = 0; j < RECORD_BYTES / 4; ++j) put(bytes + 4*j, record[j]);
        } else if (RwStreamRead(stream, bytes, RECORD_BYTES) != RECORD_BYTES) return discard(list, i);
        RwUInt32 parent = word(bytes+48);
        if (parent != UINT32_MAX && parent >= i) return discard(list, i);
        RwFrame *frame = RwFrameCreate();
        if (!frame) return discard(list, i);
        frames[i] = frame;
        vectors(&frame->modelling, bytes, TRUE);
        classify(&frame->modelling);
        if (parent != UINT32_MAX && !(update ? RwFrameAddChild(frames[parent], frame) :
                                       RwFrameAddChildNoUpdate(frames[parent], frame)))
            return discard(list, i+1);
    }
    for (RwUInt32 i = 0; i < n; ++i)
        if (!_rwPluginRegistryReadDataChunks(LibrwRwFrameRegistry(), stream, frames[i])) return discard(list, n);
    return list;
}
static RwBool sizes(const rwFrameList *list, RwUInt32 *body, RwUInt32 *total)
{
    if (!list || list->numFrames < 0 || (list->numFrames && !list->frames) || !active) return FALSE;
    uint64_t raw = 4 + (uint64_t)list->numFrames*RECORD_BYTES;
    uint64_t size = raw + rwCHUNKHEADERSIZE;
    for (RwInt32 i = 0; i < list->numFrames; ++i) {
        RwInt32 extra = _rwPluginRegistryGetSize(LibrwRwFrameRegistry(), list->frames[i]);
        if (extra < 0) return FALSE;
        size += rwCHUNKHEADERSIZE + (uint64_t)extra;
        if (size > UINT32_MAX) return FALSE;
    }
    if (size > UINT32_MAX) return FALSE;
    *body = (RwUInt32)raw; *total = (RwUInt32)size;
    return TRUE;
}
ABI RwUInt32 _rwFrameListStreamGetSize(const rwFrameList *list)
{
    RwUInt32 body, total;
    return sizes(list, &body, &total) ? total : 0;
}
ABI const rwFrameList *_rwFrameListStreamWrite(const rwFrameList *list, RwStream *stream)
{
    RwUInt32 body, total;
    unsigned char bytes[RECORD_BYTES];
    if (!stream || !sizes(list, &body, &total)) return NULL;
    if (!RwStreamWriteChunkHeader(stream, rwID_FRAMELIST, total) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, body)) return NULL;
    put(bytes, (RwUInt32)list->numFrames);
    if (!RwStreamWrite(stream, bytes, 4)) return NULL;
    for (RwInt32 i = 0; i < list->numFrames; ++i) {
        RwFrame *frame = list->frames[i];
        RwInt32 parent = -1;
        if (frame->object.parent) _rwFrameListFindFrame(list, frame->object.parent, &parent);
        vectors(&frame->modelling, bytes, FALSE);
        put(bytes+48, (RwUInt32)parent);
        put(bytes+52, frame->modelling.flags);
        if (!RwStreamWrite(stream, bytes, RECORD_BYTES)) return NULL;
    }
    for (RwInt32 i = 0; i < list->numFrames; ++i)
        if (!_rwPluginRegistryWriteDataChunks(LibrwRwFrameRegistry(), stream, list->frames[i])) return NULL;
    return list;
}
