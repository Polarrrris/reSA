// ps2import DISC GAME OUT: a data folder from the player's own PlayStation 2 disc (docs/ps2-picture.md).
//
// DISC is the disc's files, GAME the folder of the PC version. OUT gets the console's map, models, textures and
// vertex colours in PC's file formats, and links to GAME for the rest (sounds, scripts, texts, menus). Nothing of either
// is changed. The formats were read off the disc's own files; the texture order is librw's.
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

namespace fs = std::filesystem;
typedef std::vector<uint8_t> Bytes;

namespace {
enum : uint32_t {
    STRUCT = 1, STRING = 2, EXTENSION = 3, TEXTURE = 6, MATERIAL = 7, MATERIALS = 8, FRAMES = 0xe, GEOMETRY = 0xf,
    CLUMP = 0x10, ATOMIC = 0x14, NATIVE_TEXTURE = 0x15, TEXTURES = 0x16, GEOMETRIES = 0x1a, RIGHTS = 0x1f,
    SKY_MIPMAP = 0x110, SKIN = 0x116, MESHES = 0x50e, NATIVE = 0x510, PS2_134 = 0x134, NIGHT_COLOURS = 0x253f2f9,
    PIPELINE = 0x253f2f3
};
constexpr uint32_t VERSION = 0x1803ffff, PS2_PLATFORM = 4, PS2_PIPES = 0x131, SKIN_RIGHTS = 1, PC_BUILDING = 0x53f2009c;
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
        (depth != 4 && depth != 8 && depth != 32) || (format & 0xf00) != 0x500 || !(format & 0x20000))
        throw Error("a texture of an unknown format");

    uint32_t palette[256] = {};
    if (depth != 32) {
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
    const uint32_t colourSlot = pipe == 0 || pipe == 0x81 || pipe == 0x83 || pipe == 0x8f ? 2 : 99;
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

// ---- Files ----

std::string lower(std::string s)
{
    for (char &c : s) c = char(tolower((unsigned char)c));
    return s;
}
// Whatever the letters' case, which the disc has in capitals.
fs::path inside(const fs::path &folder, const std::string &name)
{
    fs::path at = folder;
    for (const fs::path &part : fs::path(name)) {
        fs::path found;
        std::error_code none;
        for (const auto &entry : fs::directory_iterator(at, none))
            if (lower(entry.path().filename().string()) == lower(part.string())) found = entry.path();
        if (found.empty()) return {};
        at = found;
    }
    return at;
}
Bytes read(const fs::path &path)
{
    std::ifstream f(path, std::ios::binary);
    Bytes b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!f && !f.eof()) throw Error("can't read " + path.string());
    return b;
}
void write(const fs::path &path, const Bytes &b)
{
    fs::create_directories(path.parent_path());
    fs::remove(path); // Never through a link into the player's own folder.
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
    if (!f) throw Error("can't write " + path.string());
}

struct Entry { uint32_t offset; uint16_t size, unused; char name[24]; };
static_assert(sizeof(Entry) == 32, "An archive's entry");
constexpr size_t SECTOR = 2048;
unsigned failures;

void archive(const fs::path &from, const fs::path &to)
{
    std::ifstream in(from, std::ios::binary);
    char magic[4] = {};
    uint32_t count = 0;
    in.read(magic, 4).read(reinterpret_cast<char *>(&count), 4);
    if (!in || memcmp(magic, "VER2", 4) || count > 65536) throw Error(from.string() + " isn't an archive");
    std::vector<Entry> list(count);
    in.read(reinterpret_cast<char *>(list.data()), std::streamsize(count * sizeof(Entry)));
    fs::create_directories(to.parent_path());
    fs::remove(to);
    std::ofstream out(to, std::ios::binary);
    size_t sector = (8 + count * sizeof(Entry) + SECTOR - 1) / SECTOR;

    const unsigned workers = std::max(1u, std::min(std::thread::hardware_concurrency(), 8u));
    const size_t step = 512;
    for (size_t first = 0; first < count; first += step) {
        const size_t last = std::min<size_t>(count, first + step);
        std::vector<Bytes> files(last - first);
        for (size_t i = first; i < last; ++i) {
            files[i - first].resize(size_t(list[i].size) * SECTOR);
            in.seekg(std::streamoff(list[i].offset) * std::streamoff(SECTOR));
            in.read(reinterpret_cast<char *>(files[i - first].data()), std::streamsize(files[i - first].size()));
            if (!in) throw Error(from.string() + " is cut short");
        }
        std::atomic<size_t> next(0);
        std::mutex saying;
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < workers; ++t)
            pool.emplace_back([&] {
                for (size_t i; (i = next++) < files.size();) {
                    const std::string name = lower(std::string(list[first + i].name, strnlen(list[first + i].name, 24)));
                    if (name.size() < 4 || (name.compare(name.size() - 4, 4, ".dff") && name.compare(name.size() - 4, 4, ".txd"))) continue;
                    try {
                        files[i] = convert({files[i].data(), files[i].size()});
                    } catch (const std::exception &e) {
                        std::lock_guard<std::mutex> lock(saying);
                        fprintf(stderr, "%s: %s: %s\n", from.filename().string().c_str(), name.c_str(), e.what());
                        ++failures;
                    }
                }
            });
        for (std::thread &t : pool) t.join();
        for (size_t i = first; i < last; ++i) {
            Bytes &b = files[i - first];
            b.resize((b.size() + SECTOR - 1) / SECTOR * SECTOR);
            if (b.size() / SECTOR > 65535) throw Error("a file is too big for the archive");
            list[i].offset = uint32_t(sector);
            list[i].size = uint16_t(b.size() / SECTOR);
            out.seekp(std::streamoff(sector) * std::streamoff(SECTOR));
            out.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
            sector += list[i].size;
        }
    }
    out.seekp(0);
    out.write("VER2", 4).write(reinterpret_cast<const char *>(&count), 4);
    out.write(reinterpret_cast<const char *>(list.data()), std::streamsize(count * sizeof(Entry)));
    if (!out) throw Error("can't write " + to.string());
    printf("%s: %u files, %zu MB\n", to.string().c_str(), count, sector * SECTOR >> 20);
}

void run(const fs::path &disc, const fs::path &game, const fs::path &out)
{
    if (inside(disc, "models/gta3.img").empty()) throw Error("no MODELS/GTA3.IMG in " + disc.string());
    if (inside(game, "models/gta3.img").empty()) throw Error("no models/gta3.img in " + game.string());
    fs::create_directories(out);
    if (fs::equivalent(out, game) || fs::equivalent(out, disc)) throw Error("the new folder can't be one of the others");

    // PC's folder, as links, a file at a time in the folders that get something of the console's.
    const auto link = [](const fs::path &from, const fs::path &to) {
        if (fs::exists(fs::symlink_status(to))) return;
        fs::create_symlink(fs::absolute(from), to);
    };
    for (const auto &entry : fs::directory_iterator(game)) {
        const std::string name = lower(entry.path().filename().string());
        if (name != "data" && name != "models") link(entry.path(), out / name);
    }
    for (const char *top : {"data", "models"}) {
        const fs::path root = inside(game, top);
        fs::create_directories(out / top);
        for (const auto &entry : fs::recursive_directory_iterator(root)) {
            const std::string name = lower(fs::relative(entry.path(), root).string());
            if (entry.is_directory()) fs::create_directories(out / top / name);
            else link(entry.path(), out / top / name);
        }
    }
    for (const char *name : {"gta3.img", "gta_int.img", "player.img", "cutscene.img"})
        archive(inside(disc, std::string("models/") + name), out / "models" / name);
    for (const char *folder : {"generic", "grass"})
        for (const auto &entry : fs::directory_iterator(inside(disc, std::string("models/") + folder))) {
            const Bytes b = read(entry.path());
            write(out / "models" / folder / lower(entry.path().filename().string()), convert({b.data(), b.size()}));
        }
    const Bytes particle = read(inside(disc, "models/particle.txd"));
    write(out / "models/particle.txd", convert({particle.data(), particle.size()}));
    // The map: what stands where, how far it's seen, and what grows on the ground.
    const fs::path maps = inside(disc, "data/maps");
    for (const auto &entry : fs::recursive_directory_iterator(maps))
        if (entry.is_regular_file())
            write(out / "data/maps" / lower(fs::relative(entry.path(), maps).string()), read(entry.path()));
    for (const char *name : {"gta.dat", "default.dat", "default.ide", "vehicles.ide", "peds.ide", "txdcut.ide", "object.dat",
                             "plants.dat", "procobj.dat", "water.dat", "water1.dat", "surfinfo.dat"})
        write(out / "data" / name, read(inside(disc, std::string("data/") + name)));
}
} // namespace

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: ps2import DISC GAME OUT\nDISC: the files of your PlayStation 2 disc. GAME: PC's data folder. OUT: a new one\n");
        return 2;
    }
    try {
        run(argv[1], argv[2], argv[3]);
    } catch (const std::exception &e) {
        fprintf(stderr, "ps2import: %s\n", e.what());
        return 1;
    }
    if (failures) fprintf(stderr, "ps2import: %u files weren't converted\n", failures);
    return failures ? 1 : 0;
}
