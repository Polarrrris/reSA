// Keep the game's RenderWare headers and GL loader out of this translation unit.
#include <rw.h>
#include <cstdint>

bool drawModel(rw::Camera *camera, const char *archive);

namespace {
constexpr int size = 256;

void drawQuad(rw::Texture *texture)
{
    rw::SetRenderState(rw::ZTESTENABLE, 0);
    rw::SetRenderState(rw::ZWRITEENABLE, 0);
    rw::SetRenderState(rw::TEXTUREFILTER, rw::Texture::LINEAR);
    rw::SetRenderStatePtr(rw::TEXTURERASTER, texture->raster);
    rw::RWDEVICE::Im2DVertex quad[4] = {};
    for (int i = 0; i < 4; ++i) {
        const float u = i & 1, v = i >> 1;
        quad[i].setScreenX(u * size);
        quad[i].setScreenY(v * size);
        quad[i].setScreenZ(rw::im2d::GetNearZ());
        quad[i].setRecipCameraZ(1.0f);
        quad[i].setColor(255, 255, 255, 255);
        quad[i].setU(u, 1.0f);
        quad[i].setV(v, 1.0f);
    }
    rw::im2d::RenderPrimitive(rw::PRIMTYPETRISTRIP, quad, 4);
    rw::SetRenderStatePtr(rw::TEXTURERASTER, nullptr);
}

bool checkPixels(const char *label)
{
    // Reject a clear-only frame or a solid untextured quad. No image is saved.
    uint8_t pixels[size * size][4];
    glReadPixels(0, 0, size, size, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    const GLenum error = glGetError();
    if (error == GL_NO_ERROR) {
        bool reds[256] = {};
        int shades = 0;
        for (auto &pixel : pixels) {
            if (!reds[pixel[0]])
                ++shades;
            reds[pixel[0]] = true;
        }
        fprintf(stderr, "librw: %s %dx%d, distinct red values: %d\n", label, size, size, shades);
        return shades >= 16;
    } else {
        fprintf(stderr, "librw: GL error 0x%x\n", error);
    }
    return false;
}

bool checkScene(rw::Texture *texture, const char *archive)
{
    rw::Camera *camera = rw::Camera::create();
    if (!camera)
        return false;
    rw::Frame *frame = rw::Frame::create();
    camera->setFrame(frame);
    camera->frameBuffer = rw::Raster::create(size, size, 0, rw::Raster::CAMERA);
    camera->zBuffer = rw::Raster::create(size, size, 0, rw::Raster::ZBUFFER);
    bool ok = false;
    if (frame && camera->frameBuffer && camera->zBuffer) {
        rw::RGBA clear = {255, 0, 255, 255};
        camera->clear(&clear, rw::Camera::CLEARIMAGE | rw::Camera::CLEARZ);
        camera->beginUpdate();
        drawQuad(texture);
        camera->endUpdate();
        ok = checkPixels("Im2D") && drawModel(camera, archive) && checkPixels("Clump");
    }
    if (camera->frameBuffer)
        camera->frameBuffer->destroy();
    if (camera->zBuffer)
        camera->zBuffer->destroy();
    camera->setFrame(nullptr);
    if (frame)
        frame->destroy();
    camera->destroy();
    return ok;
}

bool checkTexture(const char *path, const char *archive)
{
    rw::StreamFile stream;
    if (!stream.open(path, "rb")) {
        fprintf(stderr, "librw: cannot open %s\n", path);
        return false;
    }
    rw::TexDictionary *dict = nullptr;
    if (rw::findChunk(&stream, rw::ID_TEXDICTIONARY, nullptr, nullptr))
        dict = rw::TexDictionary::streamRead(&stream);
    stream.close();
    if (!dict) {
        fprintf(stderr, "librw: cannot read TXD %s\n", path);
        return false;
    }
    rw::Texture *tex = dict->find("loadsc0");
    bool ok = false;
    if (tex && tex->raster) {
        const int source = tex->raster->platform;
        tex->raster = rw::Raster::convertTexToCurrentPlatform(tex->raster);
        if (tex->raster && tex->raster->platform == rw::PLATFORM_GL3) {
            fprintf(stderr, "librw: %s %dx%d, platform %d -> GL3\n", path, tex->raster->width,
                    tex->raster->height, source);
            ok = checkScene(tex, archive);
        }
    }
    dict->destroy();
    return ok;
}
} // namespace

extern "C" __attribute__((visibility("default"))) int PortLibrwCheck(const char *path, const char *archive)
{
    SDL_Window *window = nullptr;
    rw::EngineOpenParams params = {};
    params.window = &window;
    params.width = params.height = size;
    params.windowtitle = "librw renderer check";
    if (!rw::Engine::init())
        return 1;
    rw::registerMeshPlugin();
    rw::registerNativeDataPlugin();
    rw::registerAtomicRightsPlugin();
    rw::registerMaterialRightsPlugin();
    bool ok = false;
    if (rw::Engine::open(&params)) {
        if (rw::Engine::start()) {
            if (window && SDL_GL_GetCurrentContext()) {
                fprintf(stderr, "librw: SDL %s, GL %s\n", SDL_GetCurrentVideoDriver(), glGetString(GL_RENDERER));
                ok = checkTexture(path, archive);
            }
            rw::Engine::stop();
        }
        rw::Engine::close();
    }
    rw::Engine::term();
    fprintf(stderr, "librw: renderer check %s\n", ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}
