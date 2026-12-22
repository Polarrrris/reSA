#include <rwcore.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

/* Allocate whole aligned nodes through the reader's installed memory API.
 * No PC RwFreeList implementation or PC memoryAlloc callback is involved. */
#define PALETTE_BLOCK_NODES 1024

typedef struct PaletteBlock {
    struct PaletteBlock *next;
    _rwPalQuantOctNode nodes[PALETTE_BLOCK_NODES];
} PaletteBlock;

typedef struct PalettePool {
    PaletteBlock *blocks;
    size_t used, leaves;
    unsigned depth;
} PalettePool;

static RwBool LibrwPaletteCreatePool(RwPalQuant *pq)
{
    PalettePool *pool;
    pq->root = NULL;
    pq->cubefreelist = NULL;
    if (!RwEngineInstance || !RWSRCGLOBAL(memoryFuncs).rwmalloc ||
        !RWSRCGLOBAL(memoryFuncs).rwfree) return FALSE;
    pool = RwMalloc(sizeof(*pool), rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
    if (!pool) return FALSE;
    pool->blocks = NULL;
    pool->used = PALETTE_BLOCK_NODES;
    pq->cubefreelist = (RwFreeList *)(void *)pool;
    return TRUE;
}

static _rwPalQuantOctNode *LibrwPaletteAllocNode(RwPalQuant *pq)
{
    PalettePool *pool = (PalettePool *)(void *)pq->cubefreelist;
    if (!pool) return NULL;
    if (pool->used == PALETTE_BLOCK_NODES) {
        PaletteBlock *block = RwMalloc(sizeof(*block), rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
        if (!block) return NULL;
        block->next = pool->blocks;
        pool->blocks = block;
        pool->used = 0;
    }
    return &pool->blocks->nodes[pool->used++];
}

static void LibrwPaletteDestroyPool(RwPalQuant *pq)
{
    PalettePool *pool = (PalettePool *)(void *)pq->cubefreelist;
    if (pool) {
        PaletteBlock *block = pool->blocks;
        while (block) {
            PaletteBlock *next = block->next;
            RwFree(block);
            block = next;
        }
        RwFree(pool);
    }
    pq->root = NULL;
    pq->cubefreelist = NULL;
}

/* Accumulate into a sparse RGBA trie. Quantization works on the occupied
 * leaves, not on pixels or the original driver's global splice tables. */
typedef _rwPalQuantOctNode Node;
typedef _rwPalQuantLeafNode Stats;
typedef _rwPalQuantRGBABox Box;
static unsigned depth = 6;
/* Use the original channel precision and order. Replacing the complementary
 * half's variance with a second independent sum changes near-tied cuts. */
static RwReal distance(RwRGBAReal a)
{
    return a.red*a.red + a.green*a.green + a.blue*a.blue + a.alpha*a.alpha;
}
static RwRGBAReal weighted(RwRGBA color)
{
    RwRGBAReal v;
    RwRGBARealFromRwRGBA(&v, &color);
    v.red *= 0.50936967f;
    v.blue *= 0.19420783f;
    return v;
}
#define ABI __attribute__((visibility("default")))
ABI void RwPalQuantSetMaxDepth(RwUInt32 d) { if (d && d <= RWPALQUANT_MAXDEPTH) depth = d; }
ABI RwUInt32 RwPalQuantGetMaxDepth(void) { return depth; }
ABI void RwPalQuantTerm(RwPalQuant *q) { if (q) LibrwPaletteDestroyPool(q); }

static Node *newNode(RwPalQuant *q)
{
    Node *n = LibrwPaletteAllocNode(q);
    if (n) *n = (Node){0};
    return n;
}
ABI RwBool RwPalQuantInit(RwPalQuant *q)
{
    if (!q || !LibrwPaletteCreatePool(q)) return FALSE;
    PalettePool *pool = (void *)q->cubefreelist;
    pool->depth = depth;
    pool->leaves = 0;
    q->root = newNode(q);
    if (!q->root) RwPalQuantTerm(q);
    return q->root != NULL;
}
static RwBool valid(const RwImage *im)
{
    if (!im || im->width <= 0 || im->height <= 0 || !im->cpPixels || im->stride <= 0 ||
        (size_t)im->height > SIZE_MAX / (size_t)im->stride) return FALSE;
    if (im->depth == 32) return im->width <= im->stride / 4;
    return (im->depth == 4 || im->depth == 8) && im->width <= im->stride && im->palette;
}
static Node *lookup(RwPalQuant *q, const RwImage *im, const RwUInt8 *line, int x, RwReal weight)
{
    PalettePool *pool = (void *)q->cubefreelist;
    RwRGBA c;
    if (im->depth == 32) memcpy(&c, line + 4*x, sizeof(c));
    else {
        if (im->depth == 4 && line[x] > 15) return NULL;
        c = im->palette[line[x]];
    }
    Node *n = q->root;
    for (unsigned i = 0; i < pool->depth; ++i) {
        int bit = 7 - i;
        unsigned slot = (((c.red >> bit) & 1) << 3) | (((c.green >> bit) & 1) << 2) |
                        (((c.blue >> bit) & 1) << 1) | ((c.alpha >> bit) & 1);
        Node **child = &n->Branch.dir[slot];
        if (!*child && weight > 0) *child = newNode(q);
        if (!(n = *child)) return NULL;
    }
    if (weight > 0) {
        if (!n->Leaf.weight) ++pool->leaves;
        unsigned mask = (1u << (8 - pool->depth)) - 1;
        RwRGBA low = {c.red & mask, c.green & mask, c.blue & mask, c.alpha & mask};
        RwRGBAReal v = weighted(low);
        n->Leaf.weight += weight;
        n->Leaf.var += weight * distance(v);
        RwRGBARealScale(&v, &v, weight);
        RwRGBARealAdd(&n->Leaf.ac, &n->Leaf.ac, &v);
    }
    return n;
}
ABI void RwPalQuantAddImage(RwPalQuant *q, RwImage *im, RwReal weight)
{
    if (!q || !q->root || !valid(im) || !(weight > 0) || !isfinite(weight)) return;
    for (int y = 0; y < im->height; ++y)
        for (int x = 0; x < im->width; ++x)
            if (!lookup(q, im, im->cpPixels + (size_t)y*im->stride, x, weight)) return;
}
static RwReal spread(Stats a, Stats b)
{
    if (a.weight <= 0 || b.weight <= 0) return 0;
    RwReal x = 1.0f/a.weight, y = 1.0f/b.weight;
    RwRGBAReal u, v;
    RwRGBARealScale(&u, &a.ac, x);
    RwRGBARealScale(&v, &b.ac, y);
    RwRGBARealSub(&u, &u, &v);
    return distance(u)/(x+y);
}
static void merge(Stats *a, Stats b)
{
    a->var = (a->var + b.var) + spread(*a, b);
    a->weight += b.weight;
    RwRGBARealAdd(&a->ac, &a->ac, &b.ac);
}
static Stats remainderStats(Stats whole, Stats part)
{
    whole.weight -= part.weight;
    RwRGBARealSub(&whole.ac, &whole.ac, &part.ac);
    whole.var = (whole.var - part.var) - spread(part, whole);
    return whole;
}
static RwRGBA representative(Stats s)
{
    RwRGBAReal mean;
    RwReal inverse = 1.0f / s.weight;
    RwRGBARealScale(&mean, &s.ac, inverse);
    RwReal values[] = {mean.red * 1.9632107f, mean.green, mean.blue * 5.1491227f, mean.alpha};
    RwRGBA c;
    for (int k = 0; k < 4; ++k) {
        RwReal v = values[k] * 255.99f;
        ((RwUInt8 *)&c)[k] = v >= 255 ? 255 : v > 0 ? (RwUInt8)v : 0;
    }
    return c;
}

/* Keys are quantized coordinates. The low-bit moments in terminal nodes are
 * immutable during resolution so repeated calls and new images remain valid. */
typedef struct Cell { unsigned char key[4]; } Cell;
static Cell child(Cell c, unsigned slot, unsigned half)
{
    for (int k = 0; k < 4; ++k) if (slot & (8u >> k)) c.key[k] += half;
    return c;
}
static Stats terminal(Node *n, Cell c, unsigned shift)
{
    Stats s = n->Leaf;
    if (!s.weight) return s;
    s.var -= distance(s.ac)/s.weight;
    if (s.var < 0) s.var = 0;
    RwRGBA high = {c.key[0]<<shift, c.key[1]<<shift, c.key[2]<<shift, c.key[3]<<shift};
    RwRGBAReal base = weighted(high);
    RwRGBARealScale(&base, &base, s.weight);
    RwRGBARealAdd(&s.ac, &s.ac, &base);
    return s;
}
typedef struct Tree {
    Node *root;
    unsigned width, shift;
    RwRGBA *exact;
    int colors;
} Tree;
static Stats summarize(Tree *tree, Node *n, Cell c, unsigned size)
{
    if (size == 1) {
        Stats s = terminal(n, c, tree->shift);
        if (tree->exact && s.weight) {
            n->Leaf.palIndex = tree->colors;
            tree->exact[tree->colors++] = representative(s);
        }
        return s;
    }
    n->Leaf = (Stats){0};
    for (unsigned i = 0; i < 16; ++i) if (n->Branch.dir[i])
        merge(&n->Leaf, summarize(tree, n->Branch.dir[i], child(c, i, size/2), size/2));
    return n->Leaf;
}
/* A region visit either folds cached moments or labels the occupied leaves. */
static void visit(Tree *tree, Node *n, Cell c, unsigned size, const Box *box, Stats *sum, int label)
{
    int full = 1;
    for (int k = 0; k < 4; ++k) {
        int a = c.key[k], z = a + size;
        if (z <= box->col0[k] || a >= box->col1[k]) return;
        full &= a >= box->col0[k] && z <= box->col1[k];
    }
    if (sum && full) {
        merge(sum, size == 1 ? terminal(n, c, tree->shift) : n->Leaf);
    } else if (size == 1) n->Leaf.palIndex = label;
    else for (unsigned i = 0; i < 16; ++i) if (n->Branch.dir[i])
        visit(tree, n->Branch.dir[i], child(c, i, size/2), size/2, box, sum, label);
}
static Stats measure(Tree *tree, const Box *box)
{
    Stats s = {0};
    visit(tree, tree->root, (Cell){0}, tree->width, box, &s, 0);
    return s;
}
static RwBool split(Tree *tree, Stats whole, Box *box, Box *other)
{
    RwReal best = whole.var;
    int axis = -1, cut = 0;
    for (int k = 0; k < 4; ++k) {
        int lo = box->col0[k], hi = box->col1[k];
        Box prefix = *box;
        while (hi-lo > 1) {
            int mid = (lo+hi)/2;
            prefix.col1[k] = mid;
            Stats left = measure(tree, &prefix), right = remainderStats(whole, left);
            RwReal score = left.var + right.var;
            if (left.weight > 0 && right.weight > 0 && score < best) {
                best = score; axis = k; cut = mid;
            }
            if (left.weight <= 0 || (right.weight > 0 && left.var < right.var)) lo = mid;
            else hi = mid;
        }
    }
    if (axis < 0) return FALSE;
    *other = *box;
    box->col1[axis] = other->col0[axis] = cut;
    return TRUE;
}
ABI RwInt32 RwPalQuantResolvePalette(RwRGBA *out, RwInt32 limit, RwPalQuant *q)
{
    if (!out || !q || !q->root || limit < 1 || limit > 256) return 0;
    PalettePool *pool = (void *)q->cubefreelist;
    memset(out, 0, limit * sizeof(*out));
    if (!pool->leaves) return 0;
    Tree tree = {q->root, 1u << pool->depth, 8 - pool->depth, pool->leaves <= (size_t)limit ? out : NULL, 0};
    q->Mvol[0] = summarize(&tree, q->root, (Cell){0}, tree.width);
    if (tree.exact) return tree.colors;
    q->Mcube[0] = (Box){0};
    for (int k = 0; k < 4; ++k) q->Mcube[0].col1[k] = tree.width;
    q->Mvv[0] = q->Mvol[0].var;
    int count = 1;
    while (count < limit) {
        int worst = 0;
        for (int i = 1; i < count; ++i) if (q->Mvv[i] > q->Mvv[worst]) worst = i;
        if (!(q->Mvv[worst] > 0)) break;
        if (!split(&tree, q->Mvol[worst], &q->Mcube[worst], &q->Mcube[count])) {
            q->Mvv[worst] = 0;
            continue;
        }
        q->Mvol[worst] = measure(&tree, &q->Mcube[worst]);
        q->Mvol[count] = measure(&tree, &q->Mcube[count]);
        q->Mvv[worst] = q->Mvol[worst].var;
        q->Mvv[count] = q->Mvol[count].var;
        ++count;
    }
    for (int i = 0; i < count; ++i) {
        visit(&tree, q->root, (Cell){0}, tree.width, &q->Mcube[i], NULL, i);
        out[i] = representative(q->Mvol[i]);
    }
    return count;
}
ABI void RwPalQuantMatchImage(RwUInt8 *dst, RwInt32 stride, RwInt32 bits, RwBool packed,
                              RwPalQuant *q, RwImage *im)
{
    if (!q || !q->root || !dst || !valid(im) || (bits != 4 && bits != 8)) return;
    packed = packed && bits == 4;
    if (stride < (packed ? im->width/2 + im->width%2 : im->width) ||
        (size_t)im->height > SIZE_MAX / (size_t)stride) return;
    for (int y = 0; y < im->height; ++y) {
        RwUInt8 *row = dst + (size_t)y*stride;
        for (int x = 0; x < im->width; ++x) {
            Node *n = lookup(q, im, im->cpPixels + (size_t)y*im->stride, x, 0);
            unsigned index = n ? n->Leaf.palIndex : 0;
            if (!packed) row[x] = index;
            else {
                int shift = 4*(x&1);
                row[x/2] = (row[x/2] & ~(15 << shift)) | ((index & 15) << shift);
            }
        }
    }
}
