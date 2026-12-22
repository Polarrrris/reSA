#include <rwcore.h>
#include <stddef.h>
#define ABI __attribute__((visibility("default")))
_Static_assert(sizeof(RwBBox) == 24 && offsetof(RwBBox, sup) == 0 && offsetof(RwBBox, inf) == 12, "BBox ABI");
ABI RwBBox *RwBBoxInitialize(RwBBox *box, const RwV3d *point)
{ box->inf = *point; box->sup = *point; return box; }
ABI RwBBox *RwBBoxAddPoint(RwBBox *box, const RwV3d *point)
{
#define EXTEND(axis) if (box->inf.axis > point->axis) box->inf.axis = point->axis; \
                     if (box->sup.axis < point->axis) box->sup.axis = point->axis
    EXTEND(x); EXTEND(y); EXTEND(z);
#undef EXTEND
    return box;
}
ABI RwBBox *RwBBoxCalculate(RwBBox *box, const RwV3d *points, RwInt32 count)
{
    RwBBoxInitialize(box, points);
    for (RwInt32 i = 1; i < count; ++i) RwBBoxAddPoint(box, points+i);
    return box;
}
ABI RwBool RwBBoxContainsPoint(const RwBBox *box, const RwV3d *point)
{
    return !(box->inf.x > point->x || box->inf.y > point->y || box->inf.z > point->z ||
             box->sup.x < point->x || box->sup.y < point->y || box->sup.z < point->z);
}
