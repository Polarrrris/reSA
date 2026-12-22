#include "images_abi.h"
#include "RenderWare/src/os/win/osintf.h"
#include <limits.h>
#include <string.h>

enum { extensionSize = 20, initialSize = 256 };
typedef struct Format {
    char lower[extensionSize], upper[extensionSize];
    RwImageCallBackRead read;
    RwImageCallBackWrite write;
    struct Format *next;
} Format;

static RwFreeList *pool;
static Format *formats;
static RwInt32 blockSize = 3, preallocate = 1;
static char *path;
static RwInt32 capacity;
static const RwUInt32 pathHint = rwID_IMAGEMODULE | rwMEMHINTDUR_GLOBAL | rwMEMHINTFLAG_RESIZABLE;

IMAGE_ABI void RwImageFormatSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    blockSize = count;
    preallocate = blocks;
}

RwBool LibrwImageIOOpen(void)
{
    pool = RwFreeListCreateAndPreallocateSpace(sizeof(Format), blockSize, sizeof(void *), preallocate,
                                              NULL, rwID_IMAGEMODULE | rwMEMHINTDUR_GLOBAL);
    if (!pool) return FALSE;
    path = RwMalloc(initialSize, pathHint);
    if (!path) return FALSE;
    path[0] = 0;
    capacity = initialSize;
    return TRUE;
}

void LibrwImageIOClose(void)
{
    while (formats) {
        Format *next = formats->next;
        RwFreeListFree(pool, formats);
        formats = next;
    }
    if (pool) RwFreeListDestroy(pool);
    pool = NULL;
    if (path) RwFree(path);
    path = NULL;
    capacity = 0;
}

IMAGE_ABI RwChar *RwImageGetPath(void) { return path; }

IMAGE_ABI const RwChar *RwImageSetPath(const RwChar *name)
{
    if (!path || !name) return NULL;
    size_t n = strlen(name);
    if (n >= INT_MAX) return NULL;
    if (++n > (size_t)capacity) {
        char *next = RwRealloc(path, n, pathHint);
        if (!next) {
            RwError error = {0, E_RW_NOMEM};
            RwErrorSet(&error);
            return NULL;
        }
        path = next;
        capacity = (RwInt32)n;
    }
    memmove(path, name, n);
    return name;
}

/* Despite the name, the PC call only reports the current buffer and capacity. */
IMAGE_ABI void _rwImageSwapPath(RwChar **buffer, RwInt32 *size)
{
    if (buffer) *buffer = path;
    if (size) *size = capacity;
}

static Format *lookup(const char *name)
{
    const char *dot = name ? strrchr(name, '.') : NULL;
    if (dot) for (Format *f = formats; f; f = f->next)
        if (!strcmp(dot, f->lower) || !strcmp(dot, f->upper)) return f;
    return NULL;
}

IMAGE_ABI RwBool RwImageRegisterImageFormat(const RwChar *ext, RwImageCallBackRead read,
                                            RwImageCallBackWrite write)
{
    if (!pool || !ext || !*ext) return FALSE;
    Format item = {.lower = ".", .upper = "."};
    for (size_t i = 0; i < extensionSize - 2 && ext[i]; ++i) {
        char ch = ext[i];
        item.lower[i+1] = ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
        item.upper[i+1] = ch >= 'a' && ch <= 'z' ? ch - 32 : ch;
    }
    Format *f = formats;
    while (f && strcmp(item.lower, f->lower)) f = f->next;
    if (!f) {
        f = RwFreeListAlloc(pool, rwID_IMAGEMODULE | rwMEMHINTDUR_EVENT);
        if (!f) return FALSE;
        item.next = formats;
        *f = item;
        formats = f;
    }
    if (read) f->read = read;
    if (write) f->write = write;
    return TRUE;
}

/* Snapshot both arguments: a decoder may change the search path or nest a read. */
static const char *search(const char *name, RwImageCallBackRead read, RwImage **out)
{
    if (!name || !path || !formats || !RWSRCGLOBAL(fileFuncs).rwfexist) return NULL;
    size_t n = strlen(name), p = _rwpathisabsolute(name) ? 0 : strlen(path);
    if (n > INT_MAX / 2 - extensionSize || p > INT_MAX / 2 - extensionSize - n) return NULL;
    size_t bytes = p + n + extensionSize;
    char *buffer = RwMalloc(2 * bytes, rwID_IMAGE | rwMEMHINTDUR_FUNCTION);
    if (!buffer) return NULL;
    char *prefix = buffer + bytes, *file = prefix + p + 1;
    memcpy(prefix, path, p);
    prefix[p] = 0;
    memcpy(file, name, n + 1);
    const char *found = NULL;
    do {
        char *end = strchr(prefix, ';');
        size_t len = end ? (size_t)(end - prefix) : strlen(prefix);
        memcpy(buffer, prefix, len);
        memcpy(buffer + len, file, n + 1);
        if (read) {
            if (RWSRCGLOBAL(fileFuncs).rwfexist(buffer) && (*out = read(buffer))) break;
        } else {
            for (Format *f = formats; f && !found; f = f->next) {
                strcpy(buffer + len + n, f->lower);
                if (RWSRCGLOBAL(fileFuncs).rwfexist(buffer)) found = f->lower;
                else {
                    strcpy(buffer + len + n, f->upper);
                    if (RWSRCGLOBAL(fileFuncs).rwfexist(buffer)) found = f->upper;
                }
            }
        }
        prefix = end ? end + 1 : NULL;
    } while (!found && prefix && *prefix);
    RwFree(buffer);
    return found;
}

IMAGE_ABI const RwChar *RwImageFindFileType(const RwChar *name) { return search(name, NULL, NULL); }

IMAGE_ABI RwImage *RwImageRead(const RwChar *name)
{
    Format *f = lookup(name);
    RwImage *image = NULL;
    if (f && f->read) search(name, f->read, &image);
    return image;
}

IMAGE_ABI RwImage *RwImageWrite(RwImage *image, const RwChar *name)
{
    Format *f = lookup(name);
    return image && f && f->write ? f->write(image, name) : NULL;
}

IMAGE_ABI RwImage *RwImageReadMaskedImage(const RwChar *name, const RwChar *maskName)
{
    RwImage *image = RwImageRead(name);
    if (!image || !maskName || !*maskName) return image;
    RwImage *mask = RwImageRead(maskName);
    RwBool ok = mask && RwImageMakeMask(mask) && RwImageApplyMask(image, mask);
    if (mask) RwImageDestroy(mask);
    if (ok) return image;
    RwImageDestroy(image);
    return NULL;
}
