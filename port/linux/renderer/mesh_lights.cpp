// D3D9 lighting for RenderWare's lights: directional and ambient ones only. The game turns its point
// lights into directional ones itself, so local lights switch lighting on and add nothing.
#include "mesh_pipe.h"
#include "device_light_abi.h"
#include <string.h>

static_assert(PORT_LIGHTS == LIBRW_DEVICE_LIGHT_LIMIT, "Device light slots");
static RwRGBAReal ambientLight; // The sum of the world's ambient lights.

static bool LightGlobally(RwUInt32 kind)
{
    bool lit = false;
    ambientLight.red = ambientLight.green = ambientLight.blue = 0;
    for (PortLight &light : portDraw.lights) light.on = false;
    RpWorld *world = static_cast<RpWorld *>(RWSRCGLOBAL(curWorld));
    if (!world) return false;
    RwLLLink *end = rwLinkListGetTerminator(&world->directionalLightList);
    for (RwLLLink *at = rwLinkListGetFirstLLLink(&world->directionalLightList); at != end; at = rwLLLinkGetNext(at)) {
        const RpLight *light = rwLLLinkGetData(at, RpLight, inWorld);
        if (!rwObjectTestFlags(light, kind)) continue;
        lit = true;
        if (RpLightGetType(light) != rpLIGHTDIRECTIONAL) {
            ambientLight.red += light->color.red;
            ambientLight.green += light->color.green;
            ambientLight.blue += light->color.blue;
            continue;
        }
        // D3D9's driver gives a light its device slot for life.
        const int slot = LibrwDeviceLightGetIndex(light);
        if (slot < 0 || slot >= PORT_LIGHTS) continue;
        const RwV3d *ray = RwMatrixGetAt(RwFrameGetLTM(RpLightGetFrame(light)));
        const float direction[3] = {-ray->x, -ray->y, -ray->z};
        const float color[3] = {light->color.red, light->color.green, light->color.blue};
        memcpy(portDraw.lights[slot].direction, direction, sizeof(direction));
        memcpy(portDraw.lights[slot].color, color, sizeof(color));
        portDraw.lights[slot].on = true;
    }
    return lit;
}

static bool Reaches(const RpLight *light, const RpAtomic *atomic)
{
    const RwSphere *sphere = RpAtomicGetWorldBoundingSphere(const_cast<RpAtomic *>(atomic));
    RwV3d apart;
    RwV3dSub(&apart, &sphere->center, RwMatrixGetPos(RwFrameGetLTM(RpLightGetFrame(light))));
    const RwReal reach = sphere->radius + light->radius;
    return RwV3dDotProduct(&apart, &apart) < reach * reach;
}

void PortLightAtomic(void *object)
{
    const RpAtomic *atomic = static_cast<const RpAtomic *>(object);
    portDraw.lighting = false;
    if (!(RpGeometryGetFlags(RpAtomicGetGeometry(atomic)) & rpGEOMETRYLIGHT) || !RWSRCGLOBAL(curWorld)) return;
    bool lit = LightGlobally(rpLIGHTLIGHTATOMICS);
    // A light is looked at once however many of the atomic's sectors it's in.
    RWSRCGLOBAL(lightFrame)++;
    const RwLLLink *lastSector = rwLinkListGetTerminator(&atomic->llWorldSectorsInAtomic);
    for (const RwLLLink *at = rwLinkListGetFirstLLLink(&atomic->llWorldSectorsInAtomic); at != lastSector;
         at = rwLLLinkGetNext(at)) {
        RpWorldSector *sector = rwLLLinkGetData(at, RpTie, lWorldSectorInAtomic)->worldSector;
        const RwLLLink *lastLight = rwLinkListGetTerminator(&sector->lightsInWorldSector);
        for (const RwLLLink *l = rwLinkListGetFirstLLLink(&sector->lightsInWorldSector); l != lastLight;
             l = rwLLLinkGetNext(l)) {
            RpLight *light = rwLLLinkGetData(l, RpLightTie, lightInWorldSector)->light;
            if (!light || light->lightFrame == RWSRCGLOBAL(lightFrame) ||
                !rwObjectTestFlags(light, rpLIGHTLIGHTATOMICS)) continue;
            light->lightFrame = RWSRCGLOBAL(lightFrame);
            if (!lit) lit = Reaches(light, atomic);
        }
    }
    portDraw.lighting = lit;
}

void PortLightSector(void *object)
{
    const RpWorldSector *sector = static_cast<const RpWorldSector *>(object);
    portDraw.lighting = false;
    if (!(RpWorldGetFlags(static_cast<RpWorld *>(RWSRCGLOBAL(curWorld))) & rpWORLDLIGHT)) return;
    bool lit = LightGlobally(rpLIGHTLIGHTWORLD);
    RWSRCGLOBAL(lightFrame)++;
    const RwLLLink *end = rwLinkListGetTerminator(&sector->lightsInWorldSector);
    for (const RwLLLink *at = rwLinkListGetFirstLLLink(&sector->lightsInWorldSector); !lit && at != end;
         at = rwLLLinkGetNext(at)) {
        const RpLight *light = rwLLLinkGetData(at, RpLightTie, lightInWorldSector)->light;
        lit = light && rwObjectTestFlags(light, rpLIGHTLIGHTWORLD);
    }
    portDraw.lighting = lit;
}

// RwD3D9SetSurfaceProperties (d3d9rendst.c): the diffuse from the surface's (times the colour if it isn't white, with
// its alpha), the ambient from the surface's times the ambient lights and the colour against D3DRS_AMBIENT white. A
// prelit mesh's vertex colour is the emissive term, or with a material colour the ambient one, against D3DRS_AMBIENT
// of that colour, the emissive then being the colour's ambient.
void PortSetSurface(const RpMaterial *material, RwUInt32 flags)
{
    RwvkMeshBlock &b = portDraw.block;
    const RwSurfaceProperties &surface = material->surfaceProps;
    const RwRGBA c = *RpMaterialGetColor(material);
    const bool tinted = flags & rxGEOMETRY_MODULATE && (c.red & c.green & c.blue & c.alpha) != 255;
    const bool prelit = (flags & rxGEOMETRY_PRELIT) != 0;
    const float color[4] = {tinted ? c.red / 255.0f : 1, tinted ? c.green / 255.0f : 1, tinted ? c.blue / 255.0f : 1,
                            tinted ? c.alpha / 255.0f : 1};
    const float light[3] = {ambientLight.red, ambientLight.green, ambientLight.blue};
    for (int i = 0; i < 3; ++i) {
        const float ambient = surface.ambient * color[i] * light[i];
        const bool vertexAmbient = tinted && prelit;
        b.diffuse[i] = surface.diffuse * color[i];
        b.ambientLight[i] = vertexAmbient ? color[i] : 1;
        b.ambient[i] = vertexAmbient ? 0 : ambient;
        b.emissive[i] = vertexAmbient ? ambient : 0;
    }
    b.diffuse[3] = color[3];
    portDraw.vertexColor = !prelit ? 0 : tinted ? RWVK_MESH_COLOR_AMBIENT : RWVK_MESH_COLOR_EMISSIVE;
}
