#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <strings.h>
#include <vector>
#include <rw.h>

namespace {
using Bytes = std::vector<uint8_t>;

// One fixed PC 1.0 pair from LAe2.ide (object 17697). Read only the two chunks,
// never unpack the archive or pass sector padding to librw.
bool readPair(const char *path, Bytes &dff, Bytes &txd)
{
    struct Entry {
        uint32_t sector;
        uint16_t sectors, packed;
        char name[24];
    };
    static_assert(sizeof(Entry) == 32, "IMG v2 directory entry");
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path, "rb"), fclose);
    FILE *f = file.get();
    if (!f || fseek(f, 0, SEEK_END))
        return false;
    const long length = ftell(f);
    rewind(f);
    char magic[4];
    uint32_t count;
    if (length < 8 || fread(magic, 1, 4, f) != 4 || memcmp(magic, "VER2", 4) ||
        fread(&count, 4, 1, f) != 1 || count > (length - 8) / sizeof(Entry))
        return false;
    Entry model = {}, textures = {};
    for (uint32_t i = 0; i < count && !(model.sectors && textures.sectors); ++i) {
        Entry e;
        if (fread(&e, sizeof(e), 1, f) != 1)
            return false;
        if (!strncasecmp(e.name, "carlshou1_lae2.dff", sizeof(e.name)))
            model = e;
        if (!strncasecmp(e.name, "contachou1_lae2.txd", sizeof(e.name)))
            textures = e;
    }
    auto readChunk = [&](const Entry &e, uint32_t type, Bytes &out) {
        const long start = long(e.sector) * 2048;
        const long bytes = long(e.sectors) * 2048;
        uint32_t header[3];
        if (!bytes || e.packed || start < long(8 + count * sizeof(Entry)) || start + bytes > length ||
            fseek(f, start, SEEK_SET) || fread(header, sizeof(header), 1, f) != 1 || header[0] != type ||
            header[1] > bytes - sizeof(header))
            return false;
        out.resize(sizeof(header) + header[1]);
        memcpy(out.data(), header, sizeof(header));
        return fread(out.data() + sizeof(header), 1, header[1], f) == header[1];
    };
    return readChunk(model, rw::ID_CLUMP, dff) && readChunk(textures, rw::ID_TEXDICTIONARY, txd);
}

bool render(rw::Camera *camera, rw::Clump *clump)
{
    if (clump->atomics.count() != 1)
        return false;
    rw::Atomic *atomic = rw::Atomic::fromClump(clump->atomics.link.next);
    rw::Geometry *geometry = atomic->geometry;
    if (!geometry || !geometry->numTriangles)
        return false;
    int textured = 0;
    for (int i = 0; i < geometry->matList.numMaterials; ++i) {
        rw::Texture *tex = geometry->matList.materials[i]->texture;
        if (tex && tex->raster && tex->raster->platform == rw::PLATFORM_GL3)
            ++textured;
    }
    fprintf(stderr, "librw: carlshou1_lae2.dff vertices=%d triangles=%d textured materials=%d/%d\n",
            geometry->numVertices, geometry->numTriangles, textured, geometry->matList.numMaterials);
    if (!textured)
        return false;
    auto *world = rw::World::create();
    auto *ambient = rw::Light::create(rw::Light::AMBIENT);
    ambient->setColor(0.8f, 0.8f, 0.8f);
    world->addLight(ambient);
    world->addClump(clump);
    world->addCamera(camera);
    const rw::Sphere *bounds = atomic->getWorldBoundingSphere();
    rw::Matrix view = {};
    view.lookAt(rw::makeV3d(0.45f, 1.f, -0.35f), rw::makeV3d(0.f, 0.f, 1.f));
    view.pos = rw::sub(bounds->center, rw::scale(view.at, 2.4f * bounds->radius));
    camera->getFrame()->transform(&view, rw::COMBINEREPLACE);
    camera->setFOV(60.f, 1.f);
    camera->setFarPlane(5.f * bounds->radius);
    rw::RGBA clear = {0, 0, 0, 255};
    camera->clear(&clear, rw::Camera::CLEARIMAGE | rw::Camera::CLEARZ);
    camera->beginUpdate();
    rw::SetRenderState(rw::ZTESTENABLE, 1);
    rw::SetRenderState(rw::ZWRITEENABLE, 1);
    clump->render();
    camera->endUpdate();
    world->removeCamera(camera);
    world->removeClump(clump);
    world->removeLight(ambient);
    ambient->destroy();
    world->destroy();
    return true;
}
} // namespace

bool drawModel(rw::Camera *camera, const char *archive)
{
    Bytes dff, txd;
    if (!readPair(archive, dff, txd)) {
        fprintf(stderr, "librw: missing or invalid DFF/TXD pair in %s\n", archive);
        return false;
    }
    rw::StreamMemory stream;
    stream.open(txd.data(), txd.size());
    stream.seek(12);
    auto *dict = rw::TexDictionary::streamRead(&stream);
    stream.close();
    if (!dict)
        return false;
    bool ok = false;
    FORLIST(link, dict->textures) {
        auto *texture = rw::Texture::fromDict(link);
        if (!texture->raster || !(texture->raster = rw::Raster::convertTexToCurrentPlatform(texture->raster))) {
            dict->destroy();
            return false;
        }
    }
    auto *previous = rw::TexDictionary::getCurrent();
    rw::TexDictionary::setCurrent(dict);
    rw::Texture::setLoadTextures(false);
    stream.open(dff.data(), dff.size());
    stream.seek(12);
    auto *clump = rw::Clump::streamRead(&stream);
    stream.close();
    rw::Texture::setLoadTextures(true);
    rw::TexDictionary::setCurrent(previous);
    if (clump) {
        ok = render(camera, clump);
        clump->destroy();
    }
    dict->destroy();
    return ok;
}
