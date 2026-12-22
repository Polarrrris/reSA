#include "dictionary_abi.h"
#include <stdint.h>
#include <string.h>

/* Dictionaries use the same allocator as the engine epoch that owns them. */
static RwSList *dictListCreate(RwInt32 size, RwUInt32 hint)
{
    if (size <= 0 || !RwEngineInstance || !RWSRCGLOBAL(memoryFuncs).rwmalloc || !RWSRCGLOBAL(memoryFuncs).rwfree) return NULL;
    RwSList *list = RwMalloc(sizeof(*list), hint);
    if (!list) return NULL;
    *list = (RwSList){NULL, 0, 0, size};
    return list;
}

static void dictListDestroy(RwSList *list)
{
    if (!list) return;
    if (list->listElements) RwFree(list->listElements);
    RwFree(list);
}

static void *dictListNewEntry(RwSList *list, RwUInt32 hint)
{
    if (!list || list->numElementsFilled < 0 || list->entrySize <= 0) return NULL;
    if (list->numElementsFilled == list->numElementsAlloced) {
        uint64_t capacity = list->numElementsAlloced ?
            (uint64_t)list->numElementsAlloced + list->numElementsAlloced / 4 + 1 : 20;
        uint64_t bytes = capacity * (RwUInt32)list->entrySize;
        if (capacity > INT32_MAX || bytes > UINT32_MAX || bytes > SIZE_MAX) return NULL;
        RwUInt8 *elements = RwMalloc((RwUInt32)bytes, hint | rwMEMHINTFLAG_RESIZABLE);
        if (!elements) return NULL;
        if (list->numElementsFilled)
            memcpy(elements, list->listElements, (size_t)list->numElementsFilled * list->entrySize);
        if (list->listElements) RwFree(list->listElements);
        list->listElements = elements;
        list->numElementsAlloced = (RwInt32)capacity;
    }
    return list->listElements + (size_t)list->entrySize * list->numElementsFilled++;
}

static void *dictListBegin(RwSList *list) { return list->listElements; }
static void *dictListEnd(RwSList *list)
{
    return list->listElements ? list->listElements +
        (size_t)list->entrySize * list->numElementsFilled : NULL;
}
static void *dictListEntry(RwSList *list, RwInt32 index)
{
    return list->listElements + (size_t)list->entrySize * index;
}
static RwInt32 dictListCount(const RwSList *list) { return list->numElementsFilled; }
static void dictListTrim(RwSList *list, RwInt32 count) { list->numElementsFilled -= count; }

typedef union _rwPtrDictEntry _rwPtrDictEntry;
union _rwPtrDictEntry
{
    RtDictEntryType ptrEntry;
    RtDictEntryConstType constptrEntry;
};

typedef union _rwPtrDict _rwPtrDict;
union _rwPtrDict
{
    RtDict *ptrDict;
    const RtDict *constptrDict;
};

typedef struct BinaryDict BinaryDict;
struct BinaryDict
{
    RwUInt32 size;
};

typedef struct Iterator Iterator;
struct Iterator
{
    void **cur;
    void **end;
};

/* the memory hint for a dictionary and its lists; the schema's list of dictionaries is rwMEMHINTDUR_GLOBAL */
#define rtDICTSLISTHINT rwMEMHINTDUR_EVENT

DICTIONARY_ABI RtDictSchema *RtDictSchemaInit(RtDictSchema *schema)
{
    if (!schema || schema->dictionaries) return NULL;
    schema->dictionaries = dictListCreate(sizeof(RtDict *), schema->dictChunkType | rwMEMHINTDUR_GLOBAL);
    if (schema->dictionaries == NULL)
        return NULL;
    schema->current = NULL;
    return schema;
}

DICTIONARY_ABI RwBool RtDictSchemaDestruct(RtDictSchema *schema)
{
    if (!schema) return FALSE;
    dictListDestroy(schema->dictionaries);
    schema->dictionaries = NULL;
    schema->current = NULL;
    return TRUE;
}

DICTIONARY_ABI RtDict *RtDictSchemaCreateDict(RtDictSchema *schema)
{
    RtDict *dict;
    RwUInt32 size = sizeof(RtDict);

    if (!schema || !schema->dictionaries) return NULL;
    dict = (RtDict *)RwMalloc(size, schema->dictChunkType | rtDICTSLISTHINT);
    if (dict == NULL)
    {
        return NULL;
    }

    if (_rtDictSchemaInitDict(schema, dict) == NULL)
    {
        RwFree(dict);
        return NULL;
    }

    return dict;
}

DICTIONARY_ABI RtDictSchema *RtDictSchemaAddDict(RtDictSchema *schema, RtDict *dict)
{
    RtDict **placeInSchemaDictList =
        (RtDict **)dictListNewEntry(schema->dictionaries, schema->dictChunkType | rtDICTSLISTHINT);

    if (placeInSchemaDictList == NULL)
        return NULL;

    *placeInSchemaDictList = dict;
    return schema;
}

DICTIONARY_ABI RtDictSchema *RtDictSchemaRemoveDict(RtDictSchema *schema, RtDict *dict)
{
    RtDict **current = (RtDict **)dictListBegin(schema->dictionaries);
    RtDict **end = (RtDict **)dictListEnd(schema->dictionaries);

    while (current != end)
    {
        if (dict == *current)
        {
            /* the last dictionary takes the removed one's place */
            *current =
                *(RtDict **)dictListEntry(schema->dictionaries, dictListCount(schema->dictionaries) - 1);
            dictListTrim(schema->dictionaries, 1);
            return schema;
        }
        current++;
    }

    return NULL;
}

DICTIONARY_ABI RtDict *RtDictSchemaGetCurrentDict(RtDictSchema *schema)
{
    return schema->current;
}

DICTIONARY_ABI RtDictSchema *RtDictSchemaSetCurrentDict(RtDictSchema *schema, RtDict *dict)
{
    schema->current = dict;
    return schema;
}

DICTIONARY_ABI RtDict *_rtDictSchemaInitDict(RtDictSchema *schema, RtDict *dict)
{
    dict->entries = dictListCreate(sizeof(RtDictEntryType), schema->dictChunkType | rtDICTSLISTHINT);
    if (dict->entries == NULL)
        return NULL;

    dict->schema = schema;

    if (RtDictSchemaAddDict(schema, dict) == NULL)
    {
        dictListDestroy(dict->entries);
        return NULL;
    }

    return dict;
}

DICTIONARY_ABI RwBool _rtDictDestruct(RtDict *dict)
{
    Iterator iter;

    iter.end = (void **)dictListEnd(dict->entries);
    iter.cur = (void **)dictListBegin(dict->entries);
    while (iter.cur != iter.end)
    {
        _rwPtrDictEntry ptrDictEntry;
        ptrDictEntry.ptrEntry = *iter.cur++;
        dict->schema->destroyCB(ptrDictEntry.ptrEntry);
    }

    dictListDestroy(dict->entries);
    return TRUE;
}

DICTIONARY_ABI RtDictEntryType RtDictAddEntry(RtDict *dict, RtDictEntryType entry)
{
    RtDictEntryType *slot = (RtDictEntryType *)dictListNewEntry(
        dict->entries, dict->schema->dictChunkType | rtDICTSLISTHINT);
    if (!slot) return NULL;
    if (!dict->schema->addRefCB(entry)) {
        dictListTrim(dict->entries, 1);
        return NULL;
    }
    *slot = entry;

    return (RtDictEntryType)dict;
}

DICTIONARY_ABI RtDictEntryType RtDictFindNamedEntry(RtDict *dict, const RwChar *name)
{
    Iterator iter;

    {
        RtDictEntryGetNameCallBack *getNameCB = dict->schema->getNameCB;

        iter.end = (void **)dictListEnd(dict->entries);
        iter.cur = (void **)dictListBegin(dict->entries);
        while (iter.cur != iter.end)
        {
            _rwPtrDictEntry ptrDictEntry;
            ptrDictEntry.ptrEntry = *iter.cur;
            if (strcmp(getNameCB(ptrDictEntry.constptrEntry), name) == 0)
                return ptrDictEntry.ptrEntry;
            iter.cur++;
        }
    }

    return NULL;
}

/* returning in the loop, not breaking out of it: the original has a return of its own there */
DICTIONARY_ABI const RtDict *RtDictForAllEntries(const RtDict *dict, RtDictEntryCallBack *callBack, void *data)
{
    Iterator iter;

    iter.end = (void **)dictListEnd(dict->entries);
    iter.cur = (void **)dictListBegin(dict->entries);
    while (iter.cur != iter.end)
    {
        _rwPtrDictEntry ptrDictEntry;
        ptrDictEntry.ptrEntry = *iter.cur++;
        if (callBack(ptrDictEntry.ptrEntry, data) == NULL)
            return dict;
    }

    return dict;
}

DICTIONARY_ABI RtDict *RtDictRemoveEntry(RtDict *dict, RtDictEntryType entry)
{
    Iterator iter;

    iter.end = (void **)dictListEnd(dict->entries);
    iter.cur = (void **)dictListBegin(dict->entries);
    while (iter.cur != iter.end)
    {
        RtDictEntryType *dictEntry = (RtDictEntryType *)iter.cur;
        if (*dictEntry == entry)
        {
            dict->schema->destroyCB(*dictEntry);

            /* Move the last value, never the address of a past-the-end slot. */
            *dictEntry = *(RtDictEntryType *)dictListEntry(
                dict->entries, dictListCount(dict->entries) - 1);
            dictListTrim(dict->entries, 1);
            return dict;
        }
        iter.cur++;
    }

    return NULL;
}

DICTIONARY_ABI RwBool RtDictDestroy(RtDict *dict)
{
    if (!dict || !dict->schema) return FALSE;
    if (dict == dict->schema->current)
        dict->schema->current = NULL;

    RtDictSchemaRemoveDict(dict->schema, dict);
    _rtDictDestruct(dict);

    RwFree(dict);

    return TRUE;
}

DICTIONARY_ABI RwUInt32 RtDictStreamGetSize(const RtDict *dict)
{
    RwUInt32 size = sizeof(BinaryDict) + rwCHUNKHEADERSIZE;
    Iterator iter;

    iter.end = (void **)dictListEnd(dict->entries);
    iter.cur = (void **)dictListBegin(dict->entries);
    while (iter.cur != iter.end)
    {
        RtDictEntryConstType entry = *iter.cur;

        RwUInt32 entrySize = dict->schema->streamGetSizeCB(entry);
        if (entrySize > UINT32_MAX - rwCHUNKHEADERSIZE ||
            size > UINT32_MAX - rwCHUNKHEADERSIZE - entrySize) return 0;
        size += entrySize + rwCHUNKHEADERSIZE;
        iter.cur++;
    }

    return size;
}

DICTIONARY_ABI RtDict *RtDictSchemaStreamReadDict(RtDictSchema *schema, RwStream *stream)
{
    RwUInt32 size, version;
    BinaryDict binDict;
    RtDict *dict;

    if (!schema || !stream) return NULL;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &size, &version))
        return NULL;

    if (version < schema->compatibilityVersion)
        return schema->streamReadCompatibilityCB ? schema->streamReadCompatibilityCB(stream) : NULL;

    if (size != sizeof(binDict) ||
        RwStreamRead(stream, &binDict, sizeof(binDict)) != sizeof(binDict))
        return NULL;

    (void)RwMemNative32(&binDict, sizeof(BinaryDict));

    if (binDict.size > INT32_MAX / sizeof(RtDictEntryType) ||
        (binDict.size && (!schema->streamReadCB || !schema->addRefCB || !schema->destroyCB)))
        return NULL;

    dict = RtDictSchemaCreateDict(schema);
    if (dict == NULL)
        return NULL;

    while (binDict.size != 0)
    {
        RtDictEntryType entry;
        --binDict.size;

        if (!RwStreamFindChunk(stream, schema->entryChunkType, &size, &version) ||
            (entry = schema->streamReadCB(stream)) == NULL)
        {
            RtDictDestroy(dict);
            return NULL;
        }

        if (!RtDictAddEntry(dict, entry)) {
            schema->destroyCB(entry);
            RtDictDestroy(dict);
            return NULL;
        }
        schema->destroyCB(entry);
    }

    return dict;
}

DICTIONARY_ABI const RtDict *RtDictStreamWrite(const RtDict *dict, RwStream *stream)
{
    RwUInt32 length;
    BinaryDict binDict;
    Iterator iter;

    length = RtDictStreamGetSize(dict);
    if (!length)
        return NULL;

    if (!RwStreamWriteChunkHeader(stream, dict->schema->dictChunkType, length))
        return NULL;

    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(BinaryDict)))
        return NULL;

    binDict.size = 0;
    iter.end = (void **)dictListEnd(dict->entries);
    iter.cur = (void **)dictListBegin(dict->entries);
    while (iter.cur != iter.end)
    {
        binDict.size++;
        iter.cur++;
    }

    (void)RwMemLittleEndian32(&binDict, sizeof(BinaryDict));
    if (!RwStreamWrite(stream, &binDict, sizeof(BinaryDict)))
        return NULL;

    iter.end = (void **)dictListEnd(dict->entries);
    iter.cur = (void **)dictListBegin(dict->entries);
    while (iter.cur != iter.end)
    {
        RtDictEntryConstType entry = *iter.cur;

        if (!dict->schema->streamWriteCB(entry, stream))
            return NULL;
        iter.cur++;
    }

    return dict;
}

DICTIONARY_ABI RwBool RtDictSchemaForAllDictionaries(RtDictSchema *schema, RtDictCallBack *callBack, void *data)
{
    Iterator iter;

    iter.end = (void **)dictListEnd(schema->dictionaries);
    iter.cur = (void **)dictListBegin(schema->dictionaries);
    while (iter.cur != iter.end)
    {
        _rwPtrDict ptrDict;
        ptrDict.ptrDict = (RtDict *)*iter.cur++;
        if (callBack(ptrDict.ptrDict, data) == NULL)
            break;
    }

    return TRUE;
}
