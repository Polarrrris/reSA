#include "scene.h"
#include "reader.h"
#include "nodename.h"
#include "pipelineid.h"
#include <cstring>
#include <vector>
#include <rw.h>

namespace {
const uint32_t pcVersion = 0x1803ffff;
uint32_t word(const uint8_t *p)
{
    uint32_t n;
    memcpy(&n, p, 4);
    return n;
}

// Take a bounded subchunk before passing anything to librw. Its stock stream
// reader trusts frame/geometry indices, attribute counts and plugin lengths.
struct Span {
    const uint8_t *p;
    uint32_t size;
    bool take(uint32_t type, Span &child)
    {
        if (size < 12 || word(p) != type || word(p + 8) != pcVersion || word(p + 4) > size - 12)
            return false;
        child = {p + 12, word(p + 4)};
        p += 12 + child.size;
        size -= 12 + child.size;
        return true;
    }
    // Only a selected, validated payload may enter the CPU plugin reader.
    int extension(uint32_t selected = 0, Span *payload = nullptr, Span *name = nullptr)
    {
        Span ext;
        if (!take(rw::ID_EXTENSION, ext))
            return -1;
        while (ext.size) {
            if (ext.size < 12 || word(ext.p + 4) > ext.size - 12)
                return -1;
            if (selected && word(ext.p) == selected) {
                if (!payload)
                    return 0;
                if (payload->p || word(ext.p + 8) != pcVersion)
                    return -1;
                *payload = {ext.p + 12, word(ext.p + 4)};
            }
            if (name && word(ext.p) == cpuNodeName::id) {
                if (name->p || word(ext.p + 8) != pcVersion || word(ext.p + 4) >= cpuNodeName::capacity)
                    return -1;
                *name = {ext.p + 12, word(ext.p + 4)};
            }
            uint32_t bytes = 12 + word(ext.p + 4);
            ext.p += bytes;
            ext.size -= bytes;
        }
        return 1;
    }
};

// Keep game material lookups, meshes, collision and light ownership on the PC
// side. Forward only validated HAnim, NodeName, Skin and Pipeline ID data.
struct Projection {
    std::vector<uint8_t> bytes;
    void put(uint32_t value)
    {
        const auto p = reinterpret_cast<const uint8_t *>(&value);
        bytes.insert(bytes.end(), p, p + 4);
    }
    void header(uint32_t tag, uint32_t length)
    {
        put(tag);
        put(length);
        put(pcVersion);
    }
    void body(Span s) { bytes.insert(bytes.end(), s.p - 12, s.p + s.size); }
    void extension(Span plugin)
    {
        header(rw::ID_EXTENSION, plugin.p ? 12 + plugin.size : 0);
        if (plugin.p)
            body(plugin);
    }
    void geometry(Span geo, Span skin)
    {
        header(rw::ID_GEOMETRY, 12 + geo.size + 28 + 12 + (skin.p ? 12 + skin.size : 0));
        body(geo);
        header(rw::ID_MATLIST, 16);
        header(rw::ID_STRUCT, 4);
        put(0);
        extension(skin);
    }
};

// Restrict the projection to modern PC records. librw trusts these counts and
// assigns node indices sequentially rather than preserving arbitrary indices.
struct Rig {
    bool enabled = false;
    uint32_t boneCount = 0, collision = 0;
    std::vector<LibrwHAnim> hierarchies;
    std::vector<LibrwNode> nodes;
    std::vector<LibrwSkin> skins;

    int frame(Span h, const uint8_t *data, uint32_t index)
    {
        if (h.size < 12 || word(h.p) != 0x100)
            return -1;
        const uint32_t n = word(h.p + 8);
        if (n > 128 || h.size != (n ? 20 + 12 * n : 12))
            return -1;
        if (n) {
            if (boneCount || word(h.p + 12) || word(h.p + 16) != 36)
                return 0;
            for (uint32_t j = 0; j < n; ++j) {
                const uint8_t *node = h.p + 20 + j * 12;
                if (word(node + 4) != j || (word(node + 8) & ~3u))
                    return -1;
            }
            boneCount = n;
        }
        LibrwHAnim item = {};
        item.offset = h.p - data;
        item.bytes = h.size;
        item.frame = index;
        item.count = n;
        hierarchies.push_back(item);
        return 1;
    }

    int skin(Span s, const uint8_t *data, uint32_t index, uint32_t vertices)
    {
        if (s.size < 4)
            return -1;
        const uint32_t bones = s.p[0], used = s.p[1], weights = s.p[2];
        if (!used || !weights || s.p[3] || !boneCount)
            return 0;
        if (bones != boneCount || used > bones || weights > 4)
            return -1;
        const uint32_t tail = 4 + used + 20 * vertices + bones * 64;
        if (s.size < tail + 12)
            return -1;
        if (word(s.p + tail) || word(s.p + tail + 4) || word(s.p + tail + 8))
            return 0; // Mesh palette splits retain their native path.
        if (s.size != tail + 12)
            return -1;
        for (uint32_t j = 0; j < used + 4 * vertices; ++j)
            if (s.p[4 + j] >= bones)
                return -1;
        LibrwSkin item = {};
        item.offset = s.p - data;
        item.bytes = s.size;
        item.geometry = index;
        item.vertices = vertices;
        skins.push_back(item);
        return 1;
    }
};

int checkGeometry(Span &list, const uint8_t *data, LibrwGeometry &dst, Projection &out, Rig &rig, uint32_t index)
{
    Span geometry, geo, materials, ids;
    if (!list.take(rw::ID_GEOMETRY, geometry) || !geometry.take(rw::ID_STRUCT, geo) || geo.size < 16 ||
        !geometry.take(rw::ID_MATLIST, materials) || !materials.take(rw::ID_STRUCT, ids) || ids.size < 4)
        return -1;
    Span skin = {};
    const int status = geometry.extension(rw::ID_SKIN, rig.enabled ? &skin : nullptr);
    if (status != 1)
        return status;
    if (geometry.size)
        return -1;
    const uint32_t flags = word(geo.p), nt = word(geo.p + 4), nv = word(geo.p + 8);
    const uint32_t uv = (flags >> 16) & 255, nm = word(ids.p);
    if ((flags & 0xff00ff00) || uv > 8 || word(geo.p + 12) != 1 ||
        (!uv && (flags & (rw::Geometry::TEXTURED | rw::Geometry::TEXTURED2))))
        return 0;
    if (!nv || nv > 65535 || !nt || nt > 1000000 || !nm || nm > 65535 || ids.size != 4 + 4 * nm)
        return -1;
    const bool normals = flags & rw::Geometry::NORMALS;
    const uint32_t faces = 16 + nv * ((flags & rw::Geometry::PRELIT ? 4 : 0) + 8 * uv);
    const uint32_t morph = faces + nt * 8;
    if (geo.size != morph + 24 + nv * (normals ? 24 : 12) || !word(geo.p + morph + 16) ||
        bool(word(geo.p + morph + 20)) != normals)
        return -1;
    for (uint32_t i = faces; i < morph; i += 8) {
        const uint32_t a = word(geo.p + i), b = word(geo.p + i + 4);
        if ((a >> 16) >= nv || (a & 65535) >= nv || (b >> 16) >= nv || (b & 65535) >= nm)
            return -1;
    }
    dst.geometryData = geo.p - data + 16;
    dst.geometryEnd = geo.p - data + geo.size;
    if (skin.p) {
        const int result = rig.skin(skin, data, index, nv);
        if (result != 1)
            return result;
    }
    out.geometry(geo, skin);
    return 1;
}

struct Model {
    uint32_t frameData;
    Rig rig;
    std::vector<LibrwFrame> frames;
    std::vector<Span> names;
    std::vector<LibrwGeometry> geometries;
    std::vector<LibrwAtomic> atomics;
    std::vector<Span> pipelines;
    std::vector<LibrwNodeName> decodedNames;
    std::vector<LibrwPipelineID> decodedPipelines;

    int project(const uint8_t *data, uint32_t length, Projection &out);
    bool decode(rw::Clump *clump, const uint8_t *data);
};

int Model::project(const uint8_t *data, uint32_t length, Projection &out)
{
    if (!data || length < 12)
        return -1;
    if (word(data) != rw::ID_CLUMP || word(data + 8) != pcVersion)
        return 0;
    Span input{data, length}, root, cl, frameList, frame, list, count;
    if (!input.take(rw::ID_CLUMP, root) || !root.take(rw::ID_STRUCT, cl) || cl.size != 12)
        return -1;
    const uint32_t na = word(cl.p), lights = word(cl.p + 4);
    // Bound allocations and hierarchy depth before invoking the upstream reader.
    if (!na || na > 128 || lights > 128 || word(cl.p + 8) || root.size > 32 * 1024 * 1024)
        return 0;
    if (!root.take(rw::ID_FRAMELIST, frameList) || !frameList.take(rw::ID_STRUCT, frame) || frame.size < 4)
        return -1;
    const uint32_t nf = word(frame.p);
    if (!nf || nf > 128)
        return 0;
    if (frame.size != 4 + 56 * nf)
        return -1;
    frameData = frame.p + 4 - data;
    frames.resize(nf);
    names.resize(nf);
    Span plugins[128] = {};
    uint32_t pluginBytes = 0;
    for (uint32_t i = 0; i < nf; ++i) {
        const uint8_t *record = frame.p + 4 + 56 * i;
        const uint32_t parent = word(record + 48);
        if (i ? parent >= i : parent != 0xffffffff)
            return -1;
        frames[i].parent = i ? int32_t(parent) : -1;
        frames[i].data = word(record + 52);
        const int status = frameList.extension(rw::ID_HANIM, rig.enabled ? &plugins[i] : nullptr, &names[i]);
        if (status != 1)
            return status;
        if (names[i].p)
            pluginBytes += 12 + names[i].size;
        if (plugins[i].p) {
            const int result = rig.frame(plugins[i], data, i);
            if (result != 1)
                return result;
            pluginBytes += 12 + plugins[i].size;
        }
    }
    if (frameList.size || !root.take(rw::ID_GEOMETRYLIST, list) ||
        !list.take(rw::ID_STRUCT, count) || count.size != 4)
        return -1;
    const uint32_t ng = word(count.p);
    if (!ng || ng > na)
        return 0;
    // Project only the frame and mesh graph. PC lights remain in the original
    // stream, after the last atomic, and are never instantiated twice.
    out.bytes.reserve(frame.size + list.size + 512);
    out.header(rw::ID_STRUCT, 12);
    out.put(na);
    out.put(0);
    out.put(0);
    out.header(rw::ID_FRAMELIST, 12 + frame.size + 12 * nf + pluginBytes);
    out.body(frame);
    for (uint32_t i = 0; i < nf; ++i) {
        out.header(rw::ID_EXTENSION, (plugins[i].p ? 12 + plugins[i].size : 0) +
                                    (names[i].p ? 12 + names[i].size : 0));
        if (plugins[i].p) out.body(plugins[i]);
        if (names[i].p) out.body(names[i]);
    }
    const size_t listStart = out.bytes.size();
    out.header(rw::ID_GEOMETRYLIST, 0);
    out.body(count);
    geometries.resize(ng);
    for (uint32_t i = 0; i < ng; ++i) {
        const int status = checkGeometry(list, data, geometries[i], out, rig, i);
        if (status != 1)
            return status;
    }
    if (list.size)
        return -1;
    const uint32_t listBytes = out.bytes.size() - listStart - 12;
    memcpy(out.bytes.data() + listStart + 4, &listBytes, 4);
    atomics.resize(na);
    pipelines.reserve(na);
    bool used[128] = {};
    for (auto &a : atomics) {
        Span atomic, atom, pipeline = {};
        if (!root.take(rw::ID_ATOMIC, atomic) || !atomic.take(rw::ID_STRUCT, atom) || atom.size != 16 ||
            atomic.extension(cpuPipelineID::id, &pipeline) != 1 || atomic.size ||
            (pipeline.p && pipeline.size != sizeof(uint32_t)))
            return -1;
        a.offset = atom.p - data;
        a.frame = word(atom.p);
        a.geometry = word(atom.p + 4);
        if (a.frame >= nf || a.geometry >= ng)
            return -1;
        if (word(atom.p + 8) > 255)
            return 0;
        pipelines.push_back(pipeline);
        used[a.geometry] = true;
        out.header(rw::ID_ATOMIC, 12 + atom.size + 12 + (pipeline.p ? 12 + pipeline.size : 0));
        out.body(atom);
        out.extension(pipeline);
    }
    // Unreferenced geometry is released by Clump::streamRead before return.
    for (uint32_t i = 0; i < ng; ++i)
        if (!used[i])
            return 0;
    for (uint32_t i = 0; i < lights; ++i) {
        Span index, light;
        if (!root.take(rw::ID_STRUCT, index) || index.size != 4 || word(index.p) >= nf ||
            !root.take(rw::ID_LIGHT, light))
            return -1;
    }
    Span collision = {};
    const int status = root.extension(0x0253f2fa, rig.enabled ? &collision : nullptr);
    if (collision.p)
        rig.collision = collision.p - data; // Preserve original PC collision callback and bytes.
    if (status != 1)
        return status;
    if (root.size)
        return -1;
    out.header(rw::ID_EXTENSION, 0);
    return 1;
}

bool Model::decode(rw::Clump *clump, const uint8_t *data)
{
    if (clump->countAtomics() != int(atomics.size()))
        return false;
    // FrameList_ releases its index array. Reconstruct it by parent and sibling
    // order, not by depth-first traversal: file order need not be depth-first.
    rw::Frame *byIndex[128] = {clump->getFrame()};
    for (unsigned i = 0; i < frames.size(); ++i) {
        auto *f = byIndex[i];
        if (!f || f->getParent() != (i ? byIndex[frames[i].parent] : nullptr))
            return false;
        const char *name = cpuNodeName::get(f);
        if (!name || (names[i].p && std::memcmp(name, names[i].p, names[i].size)) ||
            name[names[i].size] != 0)
            return false;
        if (names[i].p)
            decodedNames.push_back({uint32_t(names[i].p - data), names[i].size, name});
        auto &m = f->matrix;
        auto *dst = frames[i].matrix;
        memcpy(dst, &m.right, 12);
        memcpy(dst + 3, &m.up, 12);
        memcpy(dst + 6, &m.at, 12);
        memcpy(dst + 9, &m.pos, 12);
        auto *child = f->child;
        for (unsigned j = 0; j < frames.size(); ++j) {
            unsigned k = rw::streamAppendFrames ? j : frames.size() - 1 - j;
            if (frames[k].parent != int(i))
                continue;
            if (!child)
                return false;
            byIndex[k] = child;
            child = child->next;
        }
        if (child)
            return false;
    }
    for (auto &h : rig.hierarchies) {
        auto *ext = rw::HAnimData::get(byIndex[h.frame]);
        h.id = ext->id;
        auto *hierarchy = ext->hierarchy;
        if (!hierarchy) {
            if (h.count)
                return false;
            continue;
        }
        if (!h.count || hierarchy->numNodes != h.count || hierarchy->parentFrame != byIndex[h.frame])
            return false;
        h.flags = hierarchy->flags;
        h.keySize = hierarchy->interpolator->maxInterpKeyFrameSize;
        rig.nodes.resize(h.count);
        for (int i = 0; i < h.count; ++i) {
            auto &node = hierarchy->nodeInfo[i];
            rig.nodes[i] = {node.id, node.index, node.flags};
        }
        h.nodes = rig.nodes.data();
    }
    auto *link = clump->atomics.link.next;
    unsigned atomicIndex = 0;
    for (auto &a : atomics) {
        auto *atomic = rw::Atomic::fromClump(link);
        link = link->next;
        auto *g = atomic->geometry;
        if (atomic->getFrame() != byIndex[a.frame] || !g || g->numMorphTargets != 1)
            return false;
        const Span pipeline = pipelines[atomicIndex];
        const uint32_t value = cpuPipelineID::get(atomic);
        if (value != (pipeline.p ? word(pipeline.p) : 0))
            return false;
        if (pipeline.p)
            decodedPipelines.push_back({uint32_t(pipeline.p - data), atomicIndex, value});
        ++atomicIndex;
        a.flags = atomic->getFlags();
        auto &dst = geometries[a.geometry];
        if (dst.faces && dst.faces != g->triangles)
            return false;
        dst.vertices = g->numVertices;
        dst.triangles = g->numTriangles;
        dst.uvSets = g->numTexCoordSets;
        dst.colors = g->colors;
        for (unsigned i = 0; i < dst.uvSets; ++i)
            dst.uv[i] = g->texCoords[i];
        dst.faces = g->triangles;
        dst.sphere = &g->morphTargets[0].boundingSphere;
        dst.positions = g->morphTargets[0].vertices;
        dst.normals = g->morphTargets[0].normals;
        for (auto &s : rig.skins) {
            if (s.geometry != a.geometry)
                continue;
            auto *skin = rw::Skin::get(g);
            if (!skin || uint32_t(skin->numBones) != rig.boneCount || s.vertices != dst.vertices)
                return false;
            s.bones = skin->numBones;
            s.used = skin->numUsedBones;
            s.weights = skin->numWeights;
            s.boneList = skin->usedBones;
            s.indices = skin->indices;
            s.values = skin->weights;
            s.inverse = skin->inverseMatrices;
        }
    }
    return true;
}
} // namespace

int LibrwReadClumpPlugins(const uint8_t *data, uint32_t length, void *context, SceneUpload upload, bool extended)
{
    static_assert(sizeof(rw::Triangle) == 8 && sizeof(rw::V3d) == 12 && sizeof(rw::Sphere) == 16 &&
                  sizeof(rw::RGBA) == 4 && sizeof(rw::TexCoords) == 8, "Unexpected CPU vertex layout");
    if (!upload)
        return -1;
    Projection projection;
    Model model;
    model.rig.enabled = extended;
    const int result = model.project(data, length, projection);
    if (result != 1)
        return result;
    std::unique_lock<std::mutex> guard(cpuReader::mutex);
    if (!cpuReader::ready())
        return -1;
    rw::StreamMemory stream;
    stream.open(projection.bytes.data(), projection.bytes.size());
    auto *clump = rw::Clump::streamRead(&stream);
    if (!clump)
        return -1;
    bool ok = false;
    if (stream.tell() == projection.bytes.size() && model.decode(clump, data)) {
        const LibrwScene scene = {model.frameData, uint32_t(model.frames.size()), uint32_t(model.geometries.size()),
                                  uint32_t(model.atomics.size()), model.frames.data(), model.geometries.data(),
                                  model.atomics.data(), uint32_t(model.rig.hierarchies.size()),
                                  uint32_t(model.rig.skins.size()), model.rig.collision,
                                  model.rig.hierarchies.data(), model.rig.skins.data(),
                                  uint32_t(model.decodedNames.size()), uint32_t(model.decodedPipelines.size()),
                                  model.decodedNames.data(), model.decodedPipelines.data()};
        // PC material plugins can synchronously enter the texture reader.
        guard.unlock();
        ok = upload(context, scene);
        guard.lock();
    }
    clump->destroy();
    return ok ? 1 : -1;
}

int LibrwReadStaticClump(const uint8_t *data, uint32_t length, void *context, SceneUpload upload)
{
    return LibrwReadClumpPlugins(data, length, context, upload, false);
}

int LibrwReadClump(const uint8_t *data, uint32_t length, void *context, SceneUpload upload)
{
    return LibrwReadClumpPlugins(data, length, context, upload, true);
}
