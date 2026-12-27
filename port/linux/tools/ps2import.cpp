// ps2import DISC OUT: a game folder from the player's own PlayStation 2 disc (docs/ps2-picture.md), without any file of
// the PC version.
//
// DISC is an image of the American version 3.00 (SLUS-20946), OUT a new folder. It gets the disc's map, models,
// textures, sounds, music, scripts and text in the formats that the game reads. The image is only read. The formats
// were read off the disc's own files; the textures' order is librw's, reading an image and the sounds' decoder are
// reVC's ps2import's.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>

#ifdef DISC_IMAGE    // the packages for handhelds: reads .chd files, too (PortMaster-Ports, disc/image.h)
#include DISC_IMAGE
#else
typedef std::ifstream DiscFile;
#endif

namespace fs = std::filesystem;
typedef std::vector<uint8_t> Bytes;

namespace {
enum : uint32_t {
    STRUCT = 1, STRING = 2, EXTENSION = 3, TEXTURE = 6, MATERIAL = 7, MATERIALS = 8, FRAMES = 0xe, GEOMETRY = 0xf,
    CLUMP = 0x10, ATOMIC = 0x14, NATIVE_TEXTURE = 0x15, TEXTURES = 0x16, GEOMETRIES = 0x1a, RIGHTS = 0x1f,
    SKY_MIPMAP = 0x110, SKIN = 0x116, MESHES = 0x50e, NATIVE = 0x510, PS2_134 = 0x134, NIGHT_COLOURS = 0x253f2f9,
    PIPELINE = 0x253f2f3
};
constexpr uint32_t VERSION = 0x1803ffff, PS2_PLATFORM = 4, PS2_PIPES = 0x131, SKIN_RIGHTS = 1, PC_BUILDING = 0x53f2009c, PC_CAR = 0x53f2009a;
enum : uint32_t { STRIP = 1, TEXTURED = 4, PRELIT = 8, NORMALS = 16, LIGHT = 32, TEXTURED2 = 128, NATIVE_FLAG = 0x01000000 };

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

// A checked view of a file's bytes.
struct View {
    const uint8_t *data;
    size_t size;
    template <class T> T get(size_t at) const
    {
        T value;
        if (at > size || sizeof(T) > size - at) throw Error("cut short");
        memcpy(&value, data + at, sizeof(T));
        return value;
    }
    uint32_t u32(size_t at) const { return get<uint32_t>(at); }
    View part(size_t at, size_t bytes) const
    {
        if (at > size || bytes > size - at) throw Error("cut short");
        return {data + at, bytes};
    }
};
struct Out {
    Bytes bytes;
    template <class T> void put(const T &value)
    {
        const uint8_t *p = reinterpret_cast<const uint8_t *>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(T));
    }
    void raw(const void *p, size_t n) { bytes.insert(bytes.end(), (const uint8_t *)p, (const uint8_t *)p + n); }
    void raw(const View &v) { raw(v.data, v.size); }
    size_t begin(uint32_t id, uint32_t version = VERSION)
    {
        put(id), put(uint32_t(0)), put(version);
        return bytes.size();
    }
    void end(size_t start)
    {
        const uint32_t n = uint32_t(bytes.size() - start);
        memcpy(&bytes[start - 8], &n, 4);
    }
};
struct Chunk { uint32_t id, version; View body; };
std::vector<Chunk> chunks(const View &v)
{
    std::vector<Chunk> list;
    for (size_t at = 0; at + 12 <= v.size;) {
        const uint32_t id = v.u32(at), bytes = v.u32(at + 4);
        if (!id) break; // An archive's padding.
        list.push_back({id, v.u32(at + 8), v.part(at + 12, bytes)});
        at += 12 + size_t(bytes);
    }
    return list;
}
const Chunk *find(const std::vector<Chunk> &list, uint32_t id)
{
    for (const Chunk &c : list) if (c.id == id) return &c;
    return nullptr;
}
void copy(Out &out, const Chunk &c)
{
    const size_t at = out.begin(c.id, c.version);
    out.raw(c.body);
    out.end(at);
}

// ---- Textures ----

// What the GS's memory does to 4 and 8 bit pixels that are sent as wider ones.
uint32_t swizzle(uint32_t x, uint32_t y, uint32_t logw)
{
    const auto bit = [](uint32_t v, int n) { return (v >> n) & 1; };
    x ^= (bit(y, 1) ^ bit(y, 2)) << 2;
    const uint32_t nx = (x & 7) | ((x >> 1) & ~7u), ny = (y & 1) | ((y >> 1) & ~1u);
    return bit(y, 1) | bit(x, 3) << 1 | nx << 2 | ny << (logw - 1 + 2);
}

uint32_t colour(uint32_t ps2) // Its alpha's 128 is 255 here; the renderer's PS2 picture turns it back exactly.
{
    const uint32_t a = std::min(ps2 >> 24, 128u);
    return (ps2 & 0xff00) | (ps2 & 0xff) << 16 | (ps2 >> 16 & 0xff) | ((a * 255 + 64) / 128) << 24; // BGRA
}

void nativeTexture(Out &out, const Chunk &texture)
{
    const auto parts = chunks(texture.body);
    if (parts.size() < 4 || parts[0].id != STRUCT || parts[1].id != STRING || parts[2].id != STRING || parts[3].id != STRUCT)
        throw Error("unknown texture");
    if (memcmp(parts[0].body.part(0, 4).data, "PS2", 4)) throw Error("not the console's texture");
    const auto inner = chunks(parts[3].body);
    if (inner.size() < 2) throw Error("unknown texture");
    const View head = inner[0].body, data = inner[1].body;
    const uint32_t width = head.u32(0), height = head.u32(4), depth = head.u32(8), format = head.u32(12);
    const uint32_t pixelBytes = head.u32(48), paletteBytes = head.u32(52);
    if (!width || !height || width > 1024 || height > 1024 || width & (width - 1) || height & (height - 1) ||
        (depth != 4 && depth != 8 && depth != 32) || ((format & 0xf00) != 0x500 && !((format & 0xf00) == 0x100 && depth == 4)) || !(format & 0x20000))
        throw Error("a texture of an unknown format");

    uint32_t palette[256] = {};
    if ((format & 0xf00) == 0x100) { // Colours of 16 bits
        const View p = data.part(pixelBytes, paletteBytes).part(80, 32);
        for (uint32_t i = 0; i < 16; ++i) {
            const uint32_t c = p.get<uint16_t>(i * 2);
            palette[i] = colour((c & 31) << 3 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 19 | (c >> 15) << 31);
        }
    } else if (depth != 32) {
        const View p = data.part(pixelBytes, paletteBytes).part(80, depth == 4 ? 64 : 1024);
        for (uint32_t i = 0; i < (depth == 4 ? 16u : 256u); ++i) {
            const uint32_t j = depth == 8 && ((i & 0x18) == 0x10 || (i & 0x18) == 8) ? i ^ 0x18 : i;
            palette[i] = colour(p.u32(j * 4));
        }
    }
    // Each level is a packet: three registers, one of which holds its size, and the pixels.
    std::vector<std::vector<uint32_t>> levels; // Colours, or their numbers
    const View pixels = data.part(0, pixelBytes);
    bool alpha = false;
    uint32_t w = width, h = height;
    for (size_t at = 0; at + 80 <= pixels.size && w && h; w /= 2, h /= 2) {
        const uint32_t bytes = (pixels.u32(at + 64) & 0x7fff) * 16;
        const View from = pixels.part(at + 80, bytes);
        at += 80 + bytes;
        // Small ones have the size of the smallest transfer: 16 pixels of 16 bits or 8 of 32.
        const uint32_t sentW = depth == 32 ? w : std::max(w, depth == 4 ? 32u : 16u);
        uint32_t logw = 0;
        while (1u << logw < sentW) ++logw;
        const uint32_t mask = (4u << logw) - 1;
        std::vector<uint32_t> level(size_t(w) * h);
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t &to = level[size_t(y) * w + x];
                if (depth == 32) {
                    to = colour(from.u32((size_t(y) * w + x) * 4));
                    continue;
                }
                const size_t s = (size_t(y & ~3u) << logw) + (swizzle(x, y, logw) & mask);
                const uint8_t c = from.get<uint8_t>(depth == 4 ? s / 2 : s);
                to = depth == 4 ? (s & 1 ? c >> 4 : c & 15) : c;
            }
        for (uint32_t c : level) alpha |= (depth == 32 ? c : palette[c]) >> 24 != 255;
        levels.push_back(level);
        if (!(format & 0x8000)) break;
    }
    if (levels.empty()) throw Error("a texture without pixels");

    const size_t whole = out.begin(NATIVE_TEXTURE), body = out.begin(STRUCT);
    out.put(uint32_t(9)); // Direct3D 9
    out.put(parts[0].body.u32(4));
    for (int i = 1; i <= 2; ++i) {
        char name[32] = {};
        memcpy(name, parts[i].body.data, std::min<size_t>(parts[i].body.size, 31));
        out.put(name);
    }
    const bool indexed = depth != 32;
    out.put(uint32_t((alpha ? 0x500 : 0x600) | (levels.size() > 1 ? 0x8000 : 0) | (indexed ? 0x2000 : 0)));
    out.put(uint32_t(indexed ? 41 : alpha ? 21 : 22)); // D3DFMT_P8, A8R8G8B8 or X8R8G8B8
    out.put(uint16_t(width)), out.put(uint16_t(height));
    out.put(uint8_t(indexed ? 8 : 32)), out.put(uint8_t(levels.size())), out.put(uint8_t(4)), out.put(uint8_t(alpha));
    if (indexed) // Red first
        for (uint32_t c : palette) out.put((c & 0xff00ff00) | (c >> 16 & 0xff) | (c & 0xff) << 16);
    for (const auto &level : levels) {
        if (indexed) {
            out.put(uint32_t(level.size()));
            for (uint32_t c : level) out.put(uint8_t(c));
            continue;
        }
        out.put(uint32_t(level.size() * 4));
        out.raw(level.data(), level.size() * 4);
    }
    out.end(body);
    out.end(out.begin(EXTENSION));
    out.end(whole);
}

void textures(Out &out, const Chunk &dictionary)
{
    const size_t at = out.begin(TEXTURES);
    for (const Chunk &c : chunks(dictionary.body)) {
        if (c.id == STRUCT) {
            const size_t s = out.begin(STRUCT);
            out.put(uint16_t(c.body.get<uint16_t>(0))), out.put(uint16_t(2)); // Direct3D 9
            out.end(s);
        } else if (c.id == NATIVE_TEXTURE) nativeTexture(out, c);
        else copy(out, c);
    }
    out.end(at);
}

// ---- Models ----

struct Vertex {
    float position[3], uv[2][2], normal[3];
    uint8_t day[4], night[4], bones[4];
    float weights[4];
};
struct Batch { std::vector<Vertex> vertices; std::vector<bool> skipped; }; // One strip.
struct Has { bool day, night, normals, uv2, weights; };

// The arrays that a batch's transfers put side by side in the vector unit's memory.
struct Slots {
    struct Array { View data; uint32_t type, count; bool whole; };
    std::map<uint32_t, Array> at;
    uint32_t cycle = 0;
};

void finish(std::vector<Batch> &batches, Slots &slots, uint32_t count, uint32_t pipe, Has &has)
{
    if (slots.at.empty()) return;
    Batch b;
    b.vertices.resize(count);
    b.skipped.assign(count, false);
    const float scale = pipe >= 0x84 && pipe <= 0x8b ? 1 / 1024.f : 1 / 128.f;
    const uint32_t normalSlot = pipe == 0 || pipe == 0x8f ? 3 : pipe == 0x89 ? 2 : pipe >= 0x84 ? 3 : 99;
    const uint32_t colourSlot = pipe == 0 || pipe == 0x81 || pipe == 0x83 || pipe == 0x8d || pipe == 0x8f ? 2 : 99;
    const uint32_t weightSlot = pipe == 0 ? 4 : pipe == 0x89 ? 3 : 99;
    for (const auto &entry : slots.at) {
        const uint32_t slot = entry.first;
        const Slots::Array &a = entry.second;
        const uint32_t type = a.type, parts = (type >> 2 & 3) + 1, bytes = 4 >> (type & 3), step = parts * bytes;
        if (a.count < count) throw Error("a mesh with too few vertices");
        for (uint32_t i = 0; i < count; ++i) {
            Vertex &v = b.vertices[i];
            float f[4] = {};
            int32_t n[4] = {};
            for (uint32_t k = 0; k < parts; ++k) {
                const size_t at = size_t(i) * step + k * bytes;
                if (bytes == 4) f[k] = a.data.get<float>(at), n[k] = a.data.get<int32_t>(at);
                else if (bytes == 2) n[k] = a.data.get<int16_t>(at);
                else n[k] = a.data.get<int8_t>(at);
            }
            if (slot == 0) {
                for (int k = 0; k < 3; ++k) v.position[k] = bytes == 4 ? f[k] : n[k] * scale;
                if (bytes == 2) b.skipped[i] = n[3] & 0x8000;
            } else if (slot == 1) {
                for (uint32_t k = 0; k < parts; ++k) v.uv[k / 2][k % 2] = bytes == 4 ? f[k] : n[k] / 4096.f;
                has.uv2 |= parts == 4;
            } else if (slot == colourSlot) {
                for (int k = 0; k < 4; ++k) {
                    v.day[k] = uint8_t(n[k]);
                    v.night[k] = uint8_t(bytes == 2 ? n[k] >> 8 : n[k]);
                }
                has.day = true;
                has.night |= bytes == 2;
            } else if (slot == normalSlot) {
                for (int k = 0; k < 3; ++k) v.normal[k] = n[k] / 127.f;
                has.normals = true;
            } else if (slot == weightSlot) {
                for (int k = 0; k < 4; ++k) { // The bone's address in the low bits, four rows of memory each.
                    const uint32_t word = uint32_t(n[k]), bone = (word & 0x3ff) >> 2, weight = word & ~0x3ffu;
                    memcpy(&v.weights[k], &weight, 4);
                    v.bones[k] = uint8_t(bone ? bone - 1 : 0);
                }
                has.weights = true;
            } else throw Error("a mesh with unknown vertices");
        }
    }
    batches.push_back(std::move(b));
    slots.at.clear();
}

// VIF commands. The references' arrays come with their command alone.
struct Vif {
    std::vector<Batch> &batches;
    uint32_t pipe;
    Has &has;
    Slots slots;
    uint32_t count = 0;

    size_t command(uint32_t word, const View &v, size_t at)
    {
        const uint32_t op = word >> 24 & 0x7f, imm = word & 0xffff;
        uint32_t num = word >> 16 & 0xff;
        if (op >= 0x60) {
            if (!num) num = 256;
            const uint32_t type = op & 15, bytes = ((type >> 2 & 3) + 1) * (4 >> (type & 3)) * num;
            if ((type & 3) == 3) throw Error("a mesh with 5551 colours");
            slots.at[imm & 0x3ff] = {v.part(at, bytes), type, num, false};
            return (bytes + 3) & ~3u;
        }
        switch (op) {
        case 4: count = imm; return 0;                                                  // ITOP
        case 0x14: case 0x15: case 0x17: finish(batches, slots, count, pipe, has); return 0; // MSCAL, MSCALF, MSCNT
        case 0x20: return 4;                                                            // STMASK
        case 0x30: case 0x31: return 16;                                                // STROW, STCOL
        case 0: case 1: case 2: case 3: case 5: case 6: case 7: case 0x10: case 0x11: case 0x13: return 0;
        default: throw Error("a mesh with unknown commands");
        }
    }
    void run(const View &v)
    {
        for (size_t at = 0; at + 4 <= v.size;) {
            const uint32_t word = v.u32(at);
            at += 4;
            at += command(word, v, at);
        }
    }
};

std::vector<Batch> mesh(const View &v, bool plain, uint32_t pipe, Has &has)
{
    std::vector<Batch> batches;
    Vif vif = {batches, pipe, has, {}, 0};
    if (plain) { // A single tag, which covers it all.
        vif.run(v.part(16, size_t(v.u32(0) & 0xffff) * 16));
        return batches;
    }
    for (size_t at = 0; at + 16 <= v.size;) {
        const uint32_t tag = v.u32(at), address = v.u32(at + 4), first = v.u32(at + 8), second = v.u32(at + 12);
        const uint32_t kind = tag >> 28 & 7;
        const size_t bytes = size_t(tag & 0xffff) * 16;
        at += 16;
        if (kind == 3) { // ref
            vif.command(first, v, 0);
            vif.command(second, v.part(size_t(address) * 16, bytes), 0);
            continue;
        }
        if (kind != 1 && kind != 6) throw Error("a mesh with an unknown chain");
        vif.command(first, v, 0);
        vif.command(second, v, 0);
        vif.run(v.part(at, bytes));
        at += bytes;
        if (kind == 6) break;
    }
    return batches;
}

typedef std::array<uint8_t, sizeof(Vertex)> Key;
struct Triangle { uint16_t v[3], material; };

void skin(Out &out, const Chunk &c, const std::vector<Vertex> &vertices)
{
    const auto inner = chunks(c.body);
    if (inner.empty() || inner[0].body.u32(0) != PS2_PLATFORM) throw Error("an unknown skin");
    const View s = inner[0].body;
    const uint8_t bones = s.get<uint8_t>(4), used = s.get<uint8_t>(5);
    const size_t at = out.begin(SKIN, c.version);
    out.raw(s.part(4, 4));
    out.raw(s.part(8, used));
    for (const Vertex &v : vertices) out.raw(v.bones, 4);
    for (const Vertex &v : vertices) out.raw(v.weights, 16);
    out.raw(s.part(8 + used, size_t(bones) * 64));
    out.put(uint32_t(0)), out.put(uint32_t(0)), out.put(uint32_t(0)); // Not split.
    out.end(at);
}

void material(Out &out, const Chunk &c, bool dark)
{
    const size_t at = out.begin(c.id, c.version);
    for (const Chunk &part : chunks(c.body)) {
        if (part.id == STRUCT && dark) { // How much of the ambient light it takes: none
            const size_t s = out.begin(STRUCT, part.version);
            out.raw(part.body.part(0, 16)), out.put(0.0f), out.raw(part.body.part(20, part.body.size - 20));
            out.end(s);
            continue;
        }
        if (part.id != EXTENSION && part.id != TEXTURE) { copy(out, part); continue; }
        const size_t p = out.begin(part.id, part.version);
        for (const Chunk &e : chunks(part.body)) {
            if (part.id == TEXTURE && e.id == EXTENSION) { out.end(out.begin(EXTENSION)); continue; }
            if (part.id == EXTENSION && (e.id == RIGHTS || e.id == SKY_MIPMAP)) continue; // The console's pipelines.
            copy(out, e);
        }
        out.end(p);
    }
    out.end(at);
}

void geometry(Out &out, const Chunk &c)
{
    const auto parts = chunks(c.body);
    const Chunk *head = find(parts, STRUCT), *list = find(parts, MATERIALS), *extra = find(parts, EXTENSION);
    if (!head || !list || !extra) throw Error("unknown geometry");
    uint32_t flags = head->body.u32(0);
    const auto extras = chunks(extra->body);
    const Chunk *native = find(extras, NATIVE), *split = find(extras, MESHES);
    const size_t at = out.begin(GEOMETRY, c.version);
    if (!(flags & NATIVE_FLAG) || !native) {
        flags &= ~uint32_t(NATIVE_FLAG);
        for (const Chunk &p : parts) {
            if (p.id != MATERIALS) { copy(out, p); continue; }
            const size_t m = out.begin(MATERIALS, p.version);
            for (const Chunk &x : chunks(p.body)) x.id == MATERIAL ? material(out, x, false) : copy(out, x);
            out.end(m);
        }
        out.end(at);
        return;
    }
    if (head->body.u32(12) != 1) throw Error("a geometry with several shapes");

    // Which of the console's pipelines each material has says how its vertices are packed.
    std::vector<uint32_t> pipes;
    const auto listParts = chunks(list->body);
    std::vector<int32_t> same;
    for (uint32_t i = 0; i < listParts[0].body.u32(0); ++i) same.push_back(int32_t(listParts[0].body.u32(4 + i * 4)));
    for (const Chunk &m : listParts) {
        if (m.id != MATERIAL) continue;
        uint32_t pipe = 0;
        const auto own = chunks(m.body);
        if (const Chunk *e = find(own, EXTENSION))
            for (const Chunk &r : chunks(e->body))
                if (r.id == RIGHTS && r.body.u32(0) == PS2_PIPES && r.body.u32(4) >> 8 == 0x53f200) pipe = r.body.u32(4) & 0xff;
        pipes.push_back(pipe);
    }
    std::vector<uint32_t> each; // By material number.
    for (size_t i = 0, next = 0; i < same.size(); ++i) {
        if (same[i] < 0) {
            if (next >= pipes.size()) throw Error("a material is missing");
            each.push_back(pipes[next++]);
        } else each.push_back(each.at(size_t(same[i])));
    }

    if (!split) throw Error("a geometry without meshes");
    const uint32_t meshes = split->body.u32(4);
    const View n = native->body.part(12, native->body.size - 12); // Its inner size counts the unpacked arrays.
    if (n.u32(0) != PS2_PLATFORM) throw Error("another platform's geometry");
    std::vector<Vertex> vertices;
    std::map<Key, uint16_t> known;
    std::vector<Triangle> triangles;
    std::vector<uint32_t> firsts;
    Has has = {};
    size_t from = 4;
    for (uint32_t m = 0; m < meshes; ++m) {
        const uint32_t bytes = n.u32(from), plain = n.u32(from + 4), number = split->body.u32(12 + m * 8 + 4);
        firsts.push_back(uint32_t(triangles.size()));
        const uint32_t pipe = each.at(number);
        // A model without the game's pipelines has RenderWare's own, whose arrays are floats.
        std::vector<Batch> batches = mesh(n.part(from + 8, bytes), plain != 0, pipe, has);
        from += 8 + bytes;
        for (const Batch &b : batches) {
            std::vector<uint16_t> index;
            for (const Vertex &v : b.vertices) {
                Key key;
                memcpy(key.data(), &v, sizeof(v));
                const auto put = known.insert({key, uint16_t(vertices.size())});
                if (put.second) {
                    if (vertices.size() >= 65535) throw Error("too many vertices");
                    vertices.push_back(v);
                }
                index.push_back(put.first->second);
            }
            for (size_t i = 2; i < index.size(); ++i) {
                if (b.skipped[i]) continue;
                uint16_t x = index[i - 2], y = index[i - 1], z = index[i];
                if (x == y || y == z || x == z) continue;
                if (i & 1) std::swap(x, y);
                triangles.push_back({{x, y, z}, uint16_t(number)});
            }
        }
    }
    firsts.push_back(uint32_t(triangles.size()));

    flags &= ~uint32_t(NATIVE_FLAG | STRIP | PRELIT | NORMALS);
    if (has.day) flags |= PRELIT;
    if (has.normals) flags |= NORMALS;
    const uint32_t sets = flags >> 16 & 0xff ? flags >> 16 & 0xff : flags & TEXTURED2 ? 2 : flags & TEXTURED ? 1 : 0;
    const size_t s = out.begin(STRUCT, head->version);
    out.put(flags), out.put(uint32_t(triangles.size())), out.put(uint32_t(vertices.size())), out.put(uint32_t(1));
    if (has.day) for (const Vertex &v : vertices) out.raw(v.day, 4);
    for (uint32_t k = 0; k < sets; ++k)
        for (const Vertex &v : vertices) out.raw(v.uv[std::min(k, 1u)], 8);
    for (const Triangle &t : triangles) out.put(t.v[1]), out.put(t.v[0]), out.put(t.material), out.put(t.v[2]);
    out.raw(head->body.part(16, 16));
    out.put(uint32_t(1)), out.put(uint32_t(has.normals));
    for (const Vertex &v : vertices) out.raw(v.position, 12);
    if (has.normals) for (const Vertex &v : vertices) out.raw(v.normal, 12);
    out.end(s);

    const size_t l = out.begin(MATERIALS, list->version);
    // The game's pipelines add the weather's light to every model, RenderWare's only to one with the light flag.
    size_t next = 0;
    for (const Chunk &x : listParts) {
        if (x.id == MATERIAL) material(out, x, !pipes[next++] && !(flags & LIGHT));
        else copy(out, x);
    }
    out.end(l);

    const size_t e = out.begin(EXTENSION, extra->version);
    const size_t b = out.begin(MESHES);
    out.put(uint32_t(0)), out.put(meshes), out.put(uint32_t(triangles.size() * 3));
    for (uint32_t m = 0; m < meshes; ++m) {
        out.put((firsts[m + 1] - firsts[m]) * 3), out.put(split->body.u32(12 + m * 8 + 4));
        for (uint32_t i = firsts[m]; i < firsts[m + 1]; ++i)
            for (uint16_t v : triangles[i].v) out.put(uint32_t(v));
    }
    out.end(b);
    for (const Chunk &x : extras) {
        if (x.id == MESHES || x.id == NATIVE || x.id == PS2_134 || x.id == NIGHT_COLOURS || x.id == RIGHTS) continue;
        if (x.id == SKIN) {
            if (!has.weights) throw Error("a skin without weights");
            skin(out, x, vertices);
        } else copy(out, x);
    }
    if (has.night) {
        const size_t k = out.begin(NIGHT_COLOURS);
        out.put(uint32_t(1));
        for (const Vertex &v : vertices) out.raw(v.night, 4);
        out.end(k);
    }
    out.end(e);
    out.end(at);
}

bool cutscenes = false; // models/cutscene.img is being made

void atomic(Out &out, const Chunk &c)
{
    const size_t at = out.begin(ATOMIC, c.version);
    for (const Chunk &p : chunks(c.body)) {
        if (p.id != EXTENSION) { copy(out, p); continue; }
        const size_t e = out.begin(EXTENSION, p.version);
        for (const Chunk &x : chunks(p.body)) {
            if (x.id != RIGHTS || x.body.u32(0) != PS2_PIPES) { copy(out, x); continue; }
            if (x.body.u32(4) == 0x53f20080 || x.body.u32(4) == 0x53f20082) { // A building's, or it's lit as an object
                const size_t r = out.begin(PIPELINE);
                out.put(uint32_t(PC_BUILDING));
                out.end(r);
            }
            // A vehicle's or a part's for one, and in cutscenes also RenderWare's own with a reflection. PC's files have
            // this mark for parts and for cutscenes' vehicles; the others the game sets up itself
            if (x.body.u32(4) == 0x53f20084 || (cutscenes && (x.body.u32(4) == 0x1100d || x.body.u32(4) == 0x1100e))) {
                const size_t r = out.begin(PIPELINE);
                out.put(uint32_t(PC_CAR));
                out.end(r);
            }
            if (x.body.u32(4) != 0x53f20088) continue;
            const size_t r = out.begin(RIGHTS); // The console's pipeline for people: RenderWare's skin
            out.put(uint32_t(SKIN)), out.put(SKIN_RIGHTS);
            out.end(r);
        }
        out.end(e);
    }
    out.end(at);
}

void clump(Out &out, const Chunk &c)
{
    const size_t at = out.begin(CLUMP, c.version);
    for (const Chunk &p : chunks(c.body)) {
        if (p.id == ATOMIC) atomic(out, p);
        else if (p.id == GEOMETRIES) {
            const size_t g = out.begin(GEOMETRIES, p.version);
            for (const Chunk &x : chunks(p.body)) x.id == GEOMETRY ? geometry(out, x) : copy(out, x);
            out.end(g);
        } else copy(out, p);
    }
    out.end(at);
}

Bytes convert(const View &file)
{
    Out out;
    for (const Chunk &c : chunks(file)) {
        if (c.id == CLUMP) clump(out, c);
        else if (c.id == TEXTURES) textures(out, c);
        else copy(out, c);
    }
    return std::move(out.bytes);
}

// ---- The disc ----

std::string lower(std::string s)
{
    for (char &c : s) c = char(tolower((unsigned char)c));
    return s;
}
bool starts(const std::string &s, const char *with) { return s.compare(0, strlen(with), with) == 0; }
bool ends(const std::string &s, const char *with)
{
    const size_t n = strlen(with);
    return s.size() >= n && s.compare(s.size() - n, n, with) == 0;
}

constexpr size_t SECTOR = 2048;

struct Disc { // ISO 9660
    struct File { uint64_t at; uint32_t size; };
    DiscFile in;
    std::map<std::string, File> files; // Lower case, with /

    explicit Disc(const fs::path &path) : in(path, std::ios::binary)
    {
        if (!in) throw Error("can't open " + path.string());
        const Bytes start = bytes(0, 8);
        if (!memcmp(start.data(), "MComprHD", 8)) throw Error("a .chd file: unpack it first, chdman extractdvd -i DISC.chd -o DISC.iso");
        const Bytes d = bytes(16 * SECTOR, SECTOR);
        if (memcmp(&d[1], "CD001", 5)) throw Error("not a disc image with sectors of 2048 bytes (.iso)");
        const View v{d.data(), d.size()};
        folder(v.u32(158), v.u32(166), "", 0);
    }
    Bytes bytes(uint64_t at, size_t size)
    {
        Bytes b(size);
        in.clear();
        in.seekg(std::streamoff(at));
        in.read(reinterpret_cast<char *>(b.data()), std::streamsize(size));
        if (size_t(in.gcount()) != size) throw Error("the disc image is cut short");
        return b;
    }
    void folder(uint32_t sector, uint32_t size, const std::string &path, int depth)
    {
        if (depth > 8 || size > 16 << 20) throw Error("not a valid disc image");
        const Bytes d = bytes(uint64_t(sector) * SECTOR, size);
        const View v{d.data(), d.size()};
        for (size_t at = 0; at < d.size();) {
            const size_t length = d[at];
            if (!length) { // Entries don't cross sectors.
                at = (at / SECTOR + 1) * SECTOR;
                continue;
            }
            const View e = v.part(at, length);
            at += length;
            const View n = e.part(33, e.get<uint8_t>(32));
            std::string name(reinterpret_cast<const char *>(n.data), n.size);
            if (name == std::string(1, '\0') || name == "\1") continue;
            name = lower(name.substr(0, name.find(';')));
            // Names become paths of the new folder: only plain ones.
            if (name.empty() || name == "." || name == ".." || name.find_first_of(std::string("/\\:\0", 4)) != std::string::npos)
                throw Error("a file on the disc has an invalid name");
            if (e.get<uint8_t>(25) & 2) folder(e.u32(2), e.u32(10), path + name + "/", depth + 1);
            else files[path + name] = {uint64_t(e.u32(2)) * SECTOR, e.u32(10)};
        }
    }
    const File &file(const std::string &name) const
    {
        const auto f = files.find(name);
        if (f == files.end()) throw Error("the disc has no " + name);
        return f->second;
    }
    Bytes read(const std::string &name) { return bytes(file(name).at, file(name).size); }
};

void save(const fs::path &path, const Bytes &b)
{
    fs::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
    f.close();
    if (!f) throw Error("can't write " + path.string());
}
void copyOut(Disc &disc, const std::string &name, const fs::path &to)
{
    const Disc::File f = disc.file(name);
    fs::create_directories(to.parent_path());
    std::ofstream out(to, std::ios::binary);
    for (uint32_t done = 0; done < f.size;) {
        const Bytes b = disc.bytes(f.at + done, std::min(f.size - done, 8u << 20));
        out.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
        done += uint32_t(b.size());
    }
    out.close();
    if (!out) throw Error("can't write " + to.string());
}

unsigned failures;

struct Entry { uint32_t offset; uint16_t size, unused; char name[24]; };
static_assert(sizeof(Entry) == 32, "An archive's entry");

// Calls work(0) to work(count - 1) on all processors.
template <class F> void spread(size_t count, const F &work)
{
    std::atomic<size_t> next(0);
    std::mutex saying;
    std::string failed;
    std::vector<std::thread> pool;
    for (unsigned t = std::max(1u, std::min(std::thread::hardware_concurrency(), 8u)); t; --t)
        pool.emplace_back([&] {
            try {
                for (size_t i; (i = next++) < count;) work(i);
            } catch (const std::exception &e) {
                std::lock_guard<std::mutex> lock(saying);
                failed = e.what();
            }
        });
    for (std::thread &t : pool) t.join();
    if (!failed.empty()) throw Error(failed);
}

void archive(Disc &disc, const std::string &from, const fs::path &to)
{
    const Disc::File file = disc.file(from);
    const Bytes start = disc.bytes(file.at, 8);
    const uint32_t count = View{start.data(), start.size()}.u32(4);
    if (memcmp(start.data(), "VER2", 4) || count > 65536) throw Error(from + " isn't an archive");
    std::vector<Entry> list(count);
    const Bytes table = disc.bytes(file.at + 8, count * sizeof(Entry));
    memcpy(list.data(), table.data(), table.size());
    fs::create_directories(to.parent_path());
    std::ofstream out(to, std::ios::binary);
    size_t sector = (8 + count * sizeof(Entry) + SECTOR - 1) / SECTOR;

    const size_t step = 512;
    for (size_t first = 0; first < count; first += step) {
        std::vector<Bytes> files(std::min<size_t>(count - first, step));
        for (size_t i = 0; i < files.size(); ++i) {
            const Entry &e = list[first + i];
            if ((uint64_t(e.offset) + e.size) * SECTOR > uint64_t(file.size) + SECTOR) throw Error(from + " is cut short");
            files[i] = disc.bytes(file.at + uint64_t(e.offset) * SECTOR, size_t(e.size) * SECTOR);
        }
        spread(files.size(), [&](size_t i) {
            const std::string name = lower(std::string(list[first + i].name, strnlen(list[first + i].name, 24)));
            if (!ends(name, ".dff") && !ends(name, ".txd")) return;
            if (name == "mohican.dff" || name == "shirt.dff") return; // Damaged on the disc, and nothing uses them.
            try {
                files[i] = convert({files[i].data(), files[i].size()});
            } catch (const std::exception &e) {
                static std::mutex saying;
                std::lock_guard<std::mutex> lock(saying);
                fprintf(stderr, "%s: %s: %s\n", from.c_str(), name.c_str(), e.what());
                ++failures;
            }
        });
        for (size_t i = 0; i < files.size(); ++i) {
            Bytes &b = files[i];
            Entry &e = list[first + i];
            b.resize((b.size() + SECTOR - 1) / SECTOR * SECTOR);
            if (b.size() / SECTOR > 65535) throw Error("a file is too big for the archive");
            e.offset = uint32_t(sector);
            e.size = uint16_t(b.size() / SECTOR);
            out.seekp(std::streamoff(sector) * std::streamoff(SECTOR));
            out.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
            sector += e.size;
        }
    }
    out.seekp(0);
    out.write("VER2", 4).write(reinterpret_cast<const char *>(&count), 4);
    out.write(reinterpret_cast<const char *>(list.data()), std::streamsize(count * sizeof(Entry)));
    out.close();
    if (!out) throw Error("can't write " + to.string());
}

// ---- Sounds ----

#include "ps2sounds.inc"

constexpr int BANKS = 710, FIRST_SCRIPT_BANK = 147, SCRIPT_BANKS = 218, TRACKS = 1922, BANK_SOUNDS = 400;
struct Place { uint8_t pack, unused[3]; uint32_t offset, bytes; }; // Of a bank or a track
static_assert(sizeof(Place) == 12, "A line of the disc's tables");
struct Sound { uint32_t offset; int32_t loop; uint16_t rate; int16_t headroom; };
struct BankHead { uint16_t count, unused; Sound sounds[BANK_SOUNDS]; };
static_assert(sizeof(BankHead) == 4804, "A bank's head");

// The console's ADPCM as samples of 16 bits. A sound's first line is empty.
std::vector<int16_t> decode(const View &v)
{
    static const int filters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    std::vector<int16_t> out;
    int last = 0, before = 0;
    for (size_t at = 16; at + 16 <= v.size; at += 16) {
        const uint8_t *line = v.data + at;
        const int shift = line[0] & 15, *filter = filters[std::min(line[0] >> 4, 4)];
        if (line[1] == 7) break; // The end, no sound
        for (int i = 4; i < 32; ++i) {
            int s = line[i / 2] >> (i & 1) * 4 & 15;
            if (s > 7) s -= 16;
            s = (s * 4096 >> shift) + ((last * filter[0] + before * filter[1] + 32) >> 6);
            s = std::max(-32768, std::min(32767, s));
            before = last;
            last = s;
            out.push_back(int16_t(s));
        }
        if (line[1] & 1) break;
    }
    if (out.empty()) out.resize(28);
    return out;
}

template <class T> std::vector<T> table(Disc &disc, const std::string &name, size_t count)
{
    const Bytes b = disc.read(name);
    if (b.size() != count * sizeof(T)) throw Error(name + " isn't as on the American disc 3.00");
    std::vector<T> list(count);
    memcpy(list.data(), b.data(), b.size());
    return list;
}
template <class T> void save(const fs::path &path, const std::vector<T> &list)
{
    const uint8_t *p = reinterpret_cast<const uint8_t *>(list.data());
    save(path, Bytes(p, p + list.size() * sizeof(T)));
}

void sounds(Disc &disc, const fs::path &out)
{
    const char *const packs[] = {"feet", "genrl", "pain_a", "script", "spc_ea", "spc_fa", "spc_ga", "spc_na", "spc_pa"};
    const std::vector<Place> from = table<Place>(disc, "audio/config/banklkup.dat", BANKS);
    std::vector<Place> to(BANKS);
    std::vector<int> bank(BANKS);
    std::vector<std::vector<int>> order(BANKS); // Of the bank's sounds; empty: the disc's
    for (int i = 0; i < BANKS; ++i) bank[i] = i;
    for (const auto &m : movedBanks) {
        bank[m.pc] = m.disc;
        for (int r = m.first; r < m.first + m.runs; ++r)
            for (int n = 0; n < soundRuns[r].count; ++n) order[m.pc].push_back(soundRuns[r].first < 0 ? -1 : soundRuns[r].first + n);
    }
    for (size_t p = 0; p < std::size(packs); ++p) {
        const Disc::File file = disc.file(std::string("audio/sfx/") + packs[p] + "01.pak");
        std::vector<int> mine;
        for (int i = 0; i < BANKS; ++i) if (from[bank[i]].pack == p) mine.push_back(i);
        fs::create_directories(out / "audio/sfx");
        const fs::path path = out / "audio/sfx" / packs[p];
        std::ofstream f(path, std::ios::binary);
        uint32_t at = 0;
        for (size_t first = 0; first < mine.size(); first += 16) {
            std::vector<Bytes> raw(std::min<size_t>(mine.size() - first, 16)), done(raw.size());
            for (size_t i = 0; i < raw.size(); ++i) {
                const Place &b = from[bank[mine[first + i]]];
                if (uint64_t(b.offset) + sizeof(BankHead) + b.bytes > file.size) throw Error("a sound bank is damaged");
                raw[i] = disc.bytes(file.at + b.offset, sizeof(BankHead) + b.bytes);
            }
            spread(raw.size(), [&](size_t i) {
                BankHead head, mineHead = {};
                memcpy(&head, raw[i].data(), sizeof(head));
                const View data = View{raw[i].data(), raw[i].size()}.part(sizeof(head), raw[i].size() - sizeof(head));
                std::vector<int> list = order[mine[first + i]];
                if (head.count > BANK_SOUNDS || list.size() > BANK_SOUNDS) throw Error("a sound bank is damaged");
                if (list.empty()) for (int n = 0; n < head.count; ++n) list.push_back(n);
                Out samples;
                for (size_t n = 0; n < list.size(); ++n) {
                    Sound &s = mineHead.sounds[n];
                    std::vector<int16_t> pcm(28); // Nothing to hear
                    s.loop = -1, s.rate = 22050;
                    if (list[n] >= 0) {
                        if (list[n] >= head.count) throw Error("a sound bank isn't as on the American disc 3.00");
                        s = head.sounds[list[n]];
                        const uint32_t end = list[n] + 1 < head.count ? head.sounds[list[n] + 1].offset : uint32_t(data.size);
                        if (end < s.offset) throw Error("a sound bank is damaged");
                        pcm = decode(data.part(s.offset, end - s.offset));
                        if (s.loop >= 0) s.loop = std::max(0, s.loop / 16 - 1) * 28;
                        if (s.loop >= int32_t(pcm.size())) s.loop = 0;
                    }
                    s.offset = uint32_t(samples.bytes.size());
                    samples.raw(pcm.data(), pcm.size() * 2);
                }
                mineHead.count = uint16_t(list.size());
                Out whole;
                whole.put(mineHead);
                whole.raw(samples.bytes.data(), samples.bytes.size());
                done[i] = std::move(whole.bytes);
            });
            for (size_t i = 0; i < done.size(); ++i) {
                Place &b = to[mine[first + i]];
                b.pack = uint8_t(p), b.offset = at, b.bytes = uint32_t(done[i].size() - sizeof(BankHead));
                f.write(reinterpret_cast<const char *>(done[i].data()), std::streamsize(done[i].size()));
                at += uint32_t(done[i].size());
            }
        }
        const Bytes rest(4 * SECTOR); // The game reads whole sectors, past the last bank's end.
        f.write(reinterpret_cast<const char *>(rest.data()), std::streamsize(rest.size()));
        f.close();
        if (!f) throw Error("can't write " + path.string());
    }
    save(out / "audio/config/banklkup.dat", to);

    // The memory each kind of sound is loaded to: the samples are 3.5 times the console's size, and PC's game counts the
    // kinds another way. In KB.
    static const uint16_t slots[45] = {
        780, 172, 1526, 476, 333, 1130, 328, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82, 266, 160, 884, 92, 92, 92,
        92, 92, 108, 162, 162, 162, 274, 108, 54, 166, 20, 16, 12, 12, 34, 60, 44, 312, 114, 94, 4, 44};
    const Bytes old = disc.read("audio/config/bankslot.dat");
    constexpr size_t SLOT = 4820;
    const View empty = View{old.data(), old.size()}.part(2 + 8, SLOT - 8);
    Out slot;
    slot.put(uint16_t(std::size(slots)));
    uint32_t address = 0;
    for (const uint16_t kb : slots) {
        slot.put(address), slot.put(uint32_t(kb) * 1024), slot.raw(empty);
        address += uint32_t(kb) * 1024;
    }
    save(out / "audio/config/bankslot.dat", slot.bytes);

    // The scripts and the speech contexts in them count as on the disc: its numbers' places in PC's order, for the game
    // (CAEAudioUtility::LoadConsoleNumbers).
    std::vector<int16_t> numbers(SCRIPT_BANKS + NUM_CONTEXTS);
    for (int i = 0; i < SCRIPT_BANKS; ++i) numbers[bank[FIRST_SCRIPT_BANK + i] - FIRST_SCRIPT_BANK] = int16_t(i);
    for (int i = 0, pc = 0; i < NUM_CONTEXTS; ++i, ++pc) {
        while (std::count(std::begin(missingContexts), std::end(missingContexts), pc)) ++pc;
        numbers[SCRIPT_BANKS + i] = int16_t(pc);
    }
    save(out / "audio/config/ps2nums.dat", numbers);

    // Music, speech and cutscenes as they are: the game plays the console's.
    const std::vector<Place> tracks = table<Place>(disc, "audio/config/traklkup.dat", TRACKS);
    std::vector<Place> moved = tracks;
    for (const auto &m : movedTracks) moved[m.pc] = tracks[m.disc];
    save(out / "audio/config/traklkup.dat", moved);
    for (const char *name : {"eventvol", "pakfiles", "strmpaks"})
        copyOut(disc, std::string("audio/config/") + name + ".dat", out / "audio/config" / (std::string(name) + ".dat"));
    for (const auto &f : disc.files) if (starts(f.first, "audio/streams/")) copyOut(disc, f.first, out / f.first);
}

// ---- Text ----

#include "ps2texts.inc"

Bytes text(const Bytes &file)
{
    const View v{file.data(), file.size()};
    if (memcmp(v.part(4, 4).data, "TABL", 4) || v.get<uint16_t>(2) != 8) throw Error("unknown text file");
    const uint32_t tables = v.u32(8);
    if (memcmp(v.part(12, 4).data, "MAIN", 4)) throw Error("unknown text file");
    const uint32_t start = v.u32(20), keyBytes = v.u32(start + 4), textAt = start + 8 + keyBytes, textBytes = v.u32(textAt + 4);
    std::map<uint32_t, uint32_t> keys; // In order, as the game looks them up
    for (uint32_t i = 0; i < keyBytes / 8; ++i) keys[v.u32(start + 12 + i * 8)] = v.u32(start + 8 + i * 8);
    const View old = v.part(textAt + 8, textBytes);
    Bytes lines(old.data, old.data + old.size);
    for (const auto &t : pcTexts) { // New ones, and in place of those about memory cards
        keys[t.key] = uint32_t(lines.size());
        lines.insert(lines.end(), t.text, t.text + strlen(t.text) + 1);
    }
    lines.resize((lines.size() + 3) & ~size_t(3));
    Out out;
    out.raw(v.part(0, start));
    out.raw("TKEY", 4), out.put(uint32_t(keys.size() * 8));
    for (const auto &k : keys) out.put(k.second), out.put(k.first);
    out.raw("TDAT", 4), out.put(uint32_t(lines.size())), out.raw(lines.data(), lines.size());
    const uint32_t rest = uint32_t((textAt + 8 + textBytes + 3) & ~3u), by = uint32_t(out.bytes.size()) - rest;
    out.raw(v.part(rest, v.size - rest));
    for (uint32_t at = 12 + 12; at + 12 <= 12 + tables; at += 12) {
        const uint32_t moved = v.u32(at + 8) + by;
        memcpy(&out.bytes[at + 8], &moved, 4);
    }
    return std::move(out.bytes);
}

// ---- Textures that PC's game asks for by other names ----

struct Picture { std::string name; uint32_t w, h; std::vector<uint32_t> pixels; }; // Blue first
void picture(Out &out, const Picture &p)
{
    const size_t whole = out.begin(NATIVE_TEXTURE), body = out.begin(STRUCT);
    char name[64] = {};
    memcpy(name, p.name.data(), std::min<size_t>(p.name.size(), 31));
    out.put(uint32_t(9)), out.put(uint32_t(0x1102)), out.put(name);
    out.put(uint32_t(0x500)), out.put(uint32_t(21)); // A8R8G8B8
    out.put(uint16_t(p.w)), out.put(uint16_t(p.h));
    out.put(uint8_t(32)), out.put(uint8_t(1)), out.put(uint8_t(4)), out.put(uint8_t(1));
    out.put(uint32_t(p.pixels.size() * 4)), out.raw(p.pixels.data(), p.pixels.size() * 4);
    out.end(body);
    out.end(out.begin(EXTENSION));
    out.end(whole);
}
// One of `parts` equal pieces, from top to bottom, of a texture that nativeTexture made, under a new name.
void piece(Out &out, const Chunk &texture, const std::string &name, uint32_t part, uint32_t parts)
{
    const View from = chunks(texture.body).at(0).body;
    const uint32_t w = from.get<uint16_t>(80), h = from.get<uint16_t>(82), size = from.get<uint8_t>(84) / 8;
    const uint32_t levels = from.get<uint8_t>(85);
    uint32_t used = 0;
    while (used < levels && (h >> used) / parts) ++used;
    const size_t whole = out.begin(NATIVE_TEXTURE), body = out.begin(STRUCT);
    out.raw(from.part(0, 8));
    char field[32] = {};
    memcpy(field, name.data(), std::min<size_t>(name.size(), 31));
    out.raw(field, 32), out.raw(from.part(40, 42));
    out.put(uint16_t(h / parts)), out.raw(from.part(84, 1)), out.put(uint8_t(used)), out.raw(from.part(86, 2));
    size_t at = 88;
    if (size == 1) out.raw(from.part(at, 1024)), at += 1024;
    for (uint32_t level = 0; level < used; ++level) {
        const uint32_t bytes = from.u32(at), one = std::max(1u, w >> level) * ((h >> level) / parts) * size;
        out.put(one), out.raw(from.part(at + 4 + size_t(part) * one, one));
        at += 4 + bytes;
    }
    out.end(body);
    out.end(out.begin(EXTENSION));
    out.end(whole);
}
template <class F> Bytes dictionary(uint16_t count, const F &fill)
{
    Out out;
    const size_t at = out.begin(TEXTURES), s = out.begin(STRUCT);
    out.put(count), out.put(uint16_t(2));
    out.end(s);
    fill(out);
    out.end(out.begin(EXTENSION));
    out.end(at);
    return std::move(out.bytes);
}
// A copy of one of a dictionary's textures added to it
Bytes alias(const Bytes &file, const std::string &of, const std::string &name)
{
    const auto top = chunks({file.data(), file.size()});
    const auto all = chunks(top.at(0).body);
    const Chunk *from = nullptr;
    uint16_t count = 0;
    for (const Chunk &c : all)
        if (c.id == NATIVE_TEXTURE) {
            ++count;
            const char *n = reinterpret_cast<const char *>(chunks(c.body).at(0).body.part(8, 32).data);
            if (lower(std::string(n, strnlen(n, 32))) == lower(of)) from = &c;
        }
    if (!from) throw Error("no texture " + of);
    return dictionary(uint16_t(count + 1), [&](Out &out) {
        for (const Chunk &c : all) if (c.id == NATIVE_TEXTURE) copy(out, c);
        piece(out, *from, name, 0, 1);
    });
}

// PC's game draws some characters from other places of the fonts than the console's: these get the console's own there.
constexpr uint32_t CELL_W = 32, CELL_H = 40;
void fonts(Bytes &file)
{
    struct Font { uint8_t *palette, *pixels; } font[2] = {}; // font1, font2
    const auto top = chunks({file.data(), file.size()});
    for (const Chunk &c : chunks(top.at(0).body)) {
        if (c.id != NATIVE_TEXTURE) continue;
        const View t = chunks(c.body).at(0).body;
        const char *name = reinterpret_cast<const char *>(t.part(8, 32).data);
        const int n = !strncmp(name, "font1", 6) ? 0 : !strncmp(name, "font2", 6) ? 1 : -1;
        if (n < 0) continue;
        if (t.get<uint16_t>(80) != 512 || t.get<uint16_t>(82) != 512 || t.get<uint8_t>(84) != 8) throw Error("unknown fonts");
        uint8_t *at = file.data() + (t.part(88, 1024 + 4 + 512 * 512).data - file.data());
        font[n] = {at, at + 1024 + 4};
    }
    if (!font[0].pixels || !font[1].pixels) throw Error("a font is missing");
    static const struct { uint8_t font, column, row, fromFont, fromColumn, fromRow; } moves[] = {
        {0, 3, 0, 0, 10, 0},                       // #
        {0, 10, 0, 0, 11, 3},                      // The heavy &
        {0, 0, 2, 0, 0, 4},                        // The heavy !, upside down
        {1, 13, 3, 0, 13, 3},                      // The wanted level's star
        {0, 11, 3, 1, 8, 0}, {0, 13, 3, 1, 9, 0},  // [ and ]
        {1, 10, 0, 1, 11, 3},                      // &
        {1, 0, 2, 1, 0, 4},                        // !, upside down
    };
    for (const auto &m : moves) {
        const Font &to = font[m.font], &from = font[m.fromFont];
        uint8_t as[256]; // The nearest of the other palette
        for (int i = 0; i < 256; ++i) {
            int best = 1 << 30;
            for (int j = 0; j < 256; ++j) {
                int d = 0;
                for (int k = 0; k < 4; ++k) d += abs(from.palette[i * 4 + k] - to.palette[j * 4 + k]) * (k == 3 ? 4 : 1);
                if (d < best) best = d, as[i] = uint8_t(j);
            }
        }
        for (uint32_t y = 0; y < CELL_H; ++y)
            for (uint32_t x = 0; x < CELL_W; ++x)
                to.pixels[(m.row * CELL_H + y) * 512 + m.column * CELL_W + x] =
                    as[from.pixels[(m.fromRow * CELL_H + y) * 512 + m.fromColumn * CELL_W + x]];
    }
}
// And their widths there: fonts.dat has a line of eight for each of the lines below.
std::string fontWidths(const Bytes &file)
{
    std::string s(file.begin(), file.end());
    static const struct { uint8_t font, character, width; } widths[] = {{0, 10, 28}, {0, 32, 10}, {1, 10, 21}, {1, 32, 10}};
    for (const auto &w : widths) {
        size_t at = 0;
        for (int i = 0; i <= w.font; ++i) at = s.find("[PROP]", at + 1);
        for (int i = 0; i <= w.character / 8 && at != std::string::npos; ++i) at = s.find('\n', at + 1);
        if (at == std::string::npos) throw Error("unknown fonts.dat");
        ++at;
        for (int i = 0;; ++i) {
            while (s[at] == ' ' || s[at] == '\t') ++at;
            if (!isdigit((unsigned char)s[at])) throw Error("unknown fonts.dat");
            size_t end = at;
            while (isdigit((unsigned char)s[end])) ++end;
            if (i == w.character % 8) {
                s.replace(at, end - at, std::to_string(w.width));
                break;
            }
            at = end;
        }
    }
    return s;
}

void menuPictures(const fs::path &out) // The mouse's, which the console hasn't
{
    constexpr uint32_t WHITE = 0xffffffff, BLACK = 0xff000000;
    Picture mouse{"mouse", 32, 32, std::vector<uint32_t>(32 * 32)}, cross{"crosshair", 32, 32, std::vector<uint32_t>(32 * 32)};
    static const char *const arrow[] = {
        "X",
        "XX",
        "XoX",
        "XooX",
        "XoooX",
        "XooooX",
        "XoooooX",
        "XooooooX",
        "XoooooooX",
        "XooooooooX",
        "XoooooooooX",
        "XooooooXXXXX",
        "XoooXooX",
        "XooXXooX",
        "XoX  XooX",
        "XX   XooX",
        "X     XooX",
        "      XooX",
        "       XX",
    };
    for (uint32_t y = 0; y < 32; ++y) // At one and a half times its size
        for (uint32_t x = 0; x < 32; ++x) {
            const uint32_t row = y * 2 / 3, column = x * 2 / 3;
            if (row >= std::size(arrow) || column >= strlen(arrow[row]) || arrow[row][column] == ' ') continue;
            mouse.pixels[y * 32 + x] = arrow[row][column] == 'X' ? BLACK : WHITE;
        }
    for (int i = 0; i < 32; ++i) {
        if (i > 11 && i < 20) continue;
        for (int j = 14; j < 18; ++j) {
            const uint32_t c = j == 14 || j == 17 ? BLACK : WHITE;
            cross.pixels[i * 32 + j] = cross.pixels[j * 32 + i] = c;
        }
    }
    save(out / "models/fronten_pc.txd", dictionary(2, [&](Out &o) { picture(o, mouse), picture(o, cross); }));
}

void run(const fs::path &image, const fs::path &out)
{
    Disc disc(image);
    if (!disc.files.count("slus_209.46") || !disc.files.count("models/gta3.img"))
        throw Error("this isn't San Andreas' American disc (SLUS-20946)");
    const Bytes scripts = disc.read("data/script/main.scm");
    if (scripts.size() != 3133206) throw Error("this is another version of the disc: only 3.00 is known");
    fs::create_directories(out);
    if (!fs::is_empty(out)) throw Error("the new folder isn't empty");

    printf("Data, text and menus\n");
    for (const auto &f : disc.files) {
        const std::string &name = f.first;
        if (starts(name, "data/") || starts(name, "anim/") || starts(name, "models/coll/") || ends(name, ".fxp") || name == "stream.ini")
            copyOut(disc, name, out / name);
        else if (starts(name, "models/") && (ends(name, ".txd") || ends(name, ".dff"))) {
            const Bytes b = disc.read(name);
            try {
                save(out / name, convert({b.data(), b.size()}));
            } catch (const std::exception &e) {
                throw Error(name + ": " + e.what());
            }
        }
    }
    save(out / "text/american.gxt", text(disc.read("text/american.gxt")));
    const auto made = [&](const char *name) {
        std::ifstream f(out / name, std::ios::binary);
        return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    fs::copy_file(out / "models/effects.txd", out / "models/effectspc.txd");
    fs::copy_file(out / "models/ps2btns.txd", out / "models/pcbtns.txd");
    save(out / "models/txd/loadscs.txd", alias(made("models/txd/loadscs.txd"), "loadsc0", "title_pc_US"));
    save(out / "models/fronten1.txd", alias(made("models/fronten1.txd"), "radio_playback", "radio_TPLAYER"));
    menuPictures(out);
    Bytes letters = made("models/fonts.txd");
    fonts(letters);
    save(out / "models/fonts.txd", letters);
    const std::string widths = fontWidths(made("data/fonts.dat"));
    save(out / "data/fonts.dat", Bytes(widths.begin(), widths.end()));
    const Bytes particle = made("models/particle.txd");
    save(out / "models/grass/plant1.txd", dictionary(9, [&](Out &o) { // The console has the four of a kind in one.
        for (const Chunk &c : chunks(chunks({particle.data(), particle.size()}).at(0).body)) {
            if (c.id != NATIVE_TEXTURE) continue;
            const std::string name = reinterpret_cast<const char *>(chunks(c.body).at(0).body.part(8, 32).data);
            if (!starts(name, "txgrassbig")) continue;
            for (uint32_t i = 0; i < 4; ++i) piece(o, c, "txgrass" + name.substr(10) + "_" + std::to_string(i), i, 4);
            if (name == "txgrassbig0") piece(o, c, "gras07Si", 0, 4);
        }
    }));
    printf("Sounds and music\n");
    sounds(disc, out);
    for (const char *name : {"gta3", "gta_int", "player", "cutscene"}) {
        printf("%s.img\n", name);
        cutscenes = !strcmp(name, "cutscene");
        archive(disc, std::string("models/") + name + ".img", out / "models" / (std::string(name) + ".img"));
    }
}
} // namespace

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: ps2import DISC.iso NEW_FOLDER\nThe disc is the American version 3.00. The folder takes 5 GB\n");
        return 2;
    }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    try {
        run(argv[1], argv[2]);
    } catch (const std::exception &e) {
        fprintf(stderr, "ps2import: %s\n", e.what());
        return 1;
    }
    if (failures) fprintf(stderr, "ps2import: %u files weren't converted, the rest is complete\n", failures);
    printf("Done. Start the game with --data %s\n", argv[2]);
    return 0;
}
