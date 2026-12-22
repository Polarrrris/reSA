/* The optional graph callbacks use the in-tree bameshop.c adjacency,
 * winding and tunnel cost rules. The reader owns grouping, storage and
 * emission; these routines operate on one material's scratch graph. */
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <rwcore.h>
#include <rpworld.h>
#define ABI __attribute__((visibility("default")))
#define RwMin(a,b) ((a) < (b) ? (a) : (b))
#define TRISTRIPNUMBINS 4
#define TRISTRIPWINDINGSWAP 3
#define TRISTRIPCOSTBASE 40000
#define TRISTRIPCOSTFAN 10000
typedef struct _rpTriStripTunnel _rpTriStripTunnel;

struct _rpTriStripTunnel
{
    RwUInt32 length;
    RwUInt32 maxLength;
    RpTriStripEdge **edges;
    RpTriStripPolygon **polygons;
};

typedef struct _rpTriStripTunnelStack _rpTriStripTunnelStack;

struct _rpTriStripTunnelStack
{
    RpTriStripEdge *edge;
    RpTriStripPolygon *polygon;
    RwUInt32 length;
};

typedef struct _rpTriStripVertex _rpTriStripVertex;

struct _rpTriStripVertex
{
    RwUInt32 numEdges;
    RwLinkList triangleList;
};

typedef struct _rpTriStripEdge _rpTriStripEdge;

struct _rpTriStripEdge
{
    RpTriStripEdge *edge;
    RwLLLink inVertexLink;
};
static void _rpTriStripTunnelEdges(_rpTriStripTunnel *tunnel);
static RwUInt32 _rpTriStripPolygonNumStripEdges(RpTriStripPolygon *polygon);
static RwBool _rpTriStripTunnelCheckStrips(_rpTriStripTunnel *tunnel);
static RwUInt32 _rpTriStripTunnelCost(_rpTriStripTunnel *tunnel, RpTriStripTunnelData *tunnelData);
static RpTriStripEdge *_rpTriStripEdgeFindNext(RpTriStripEdge *edge, RpTriStripPolygon *polygon,
                                               RxVertexIndex otherIndex, RwUInt32 testFrame);
static RpTriStripMesh *_rpTriStripMeshCreate(RpBuildMeshTriangle **triangles, RwUInt32 numTriangles);
static void _rpTriStripMeshCreateOutput(RpTriStripMesh *inMesh, RpMesh *outMesh, RpTriStripData *data);
static void _rpTriStripGetStrip(RwLLLink *link, RpTriStripPolygon **polygon1, RpTriStripPolygon **polygon2,
                                RpTriStripPolygon **polygon3, RxVertexIndex *index1, RxVertexIndex *index2,
                                RxVertexIndex *index3);
static RwBool _rpTriStripPolygonSharedVertex4(RpTriStripPolygon *poly1, RpTriStripPolygon *poly2,
                                              RpTriStripPolygon *poly3, RpTriStripPolygon *poly4)
{
    RwUInt32 i, j, k, l;

    for (i = 0; i < poly1->numEdges; i++)
    {
        for (j = 0; j < poly2->numEdges; j++)
        {
            if (poly1->vertIndex[i] == poly2->vertIndex[j])
            {
                break;
            }
        }

        if (j < poly2->numEdges)
        {
            for (k = 0; k < poly3->numEdges; k++)
            {
                if (poly1->vertIndex[i] == poly3->vertIndex[k])
                {
                    break;
                }
            }

            if (k < poly3->numEdges)
            {
                for (l = 0; l < poly4->numEdges; l++)
                {
                    if (poly1->vertIndex[i] == poly4->vertIndex[l])
                    {
                        break;
                    }
                }

                if (l < poly3->numEdges)
                {
                    return TRUE;
                }
            }
        }
    }

    return FALSE;
}

static RxVertexIndex _rpTriStripPolygonSharedVertex3(RpTriStripPolygon *polygon1, RpTriStripPolygon *polygon2,
                                                     RpTriStripPolygon *polygon3)
{
    RwUInt32 i, j, k;

    for (i = 0; i < polygon1->numEdges; i++)
    {
        for (j = 0; j < polygon2->numEdges; j++)
        {
            if (polygon1->vertIndex[i] == polygon2->vertIndex[j])
            {
                for (k = 0; k < polygon3->numEdges; k++)
                {
                    if (polygon1->vertIndex[i] == polygon3->vertIndex[k])
                    {
                        goto found;
                    }
                }
            }
        }
    }

found:
    return polygon1->vertIndex[i];
}

static RxVertexIndex _rpTriStripPolygonSharedVertex2(RpTriStripPolygon *polygon1, RpTriStripPolygon *polygon2)
{
    RwUInt32 i, j;

    for (i = 0; i < polygon1->numEdges; i++)
    {
        for (j = 0; j < polygon2->numEdges; j++)
        {
            if (polygon1->vertIndex[i] == polygon2->vertIndex[j])
            {
                goto found;
            }
        }
    }

found:
    return polygon1->vertIndex[i];
}

static RxVertexIndex _rpTriStripPolygonOtherSharedVertex2(RpTriStripPolygon *polygon1, RpTriStripPolygon *polygon2,
                                                          RxVertexIndex index)
{
    RwUInt32 i, j;

    for (i = 0; i < polygon1->numEdges; i++)
    {
        if (index != polygon1->vertIndex[i])
        {
            for (j = 0; j < polygon2->numEdges; j++)
            {
                if (polygon1->vertIndex[i] == polygon2->vertIndex[j])
                {
                    goto found;
                }
            }
        }
    }

found:
    return polygon1->vertIndex[i];
}

static RxVertexIndex _rpTriStripPolygonOtherVertex(RpTriStripPolygon *polygon, RxVertexIndex index1,
                                                   RxVertexIndex index2)
{
    RwUInt32 i;

    for (i = 0; i < polygon->numEdges; i++)
    {
        if (index1 != polygon->vertIndex[i] && index2 != polygon->vertIndex[i])
        {
            break;
        }
    }

    return polygon->vertIndex[i];
}

static void _rpTriStripTunnelEdges(_rpTriStripTunnel *tunnel)
{
    RwUInt32 i;

    for (i = 0; i < tunnel->length; i++)
    {
        if (tunnel->edges[i]->strip)
        {
            tunnel->edges[i]->strip = FALSE;
        }
        else
        {
            tunnel->edges[i]->strip = TRUE;
        }
    }
}

static RwUInt32 _rpTriStripPolygonNumStripEdges(RpTriStripPolygon *polygon)
{
    RwUInt32 i;
    RwUInt32 numStripEdges = 0;

    for (i = 0; i < polygon->numEdges; i++)
    {
        if (polygon->edges[i]->strip)
        {
            numStripEdges++;
        }
    }

    return numStripEdges;
}

static void _rpTriStripMeshComplementTunnel(RpTriStripMesh *mesh, _rpTriStripTunnel *tunnel)
{
    RwUInt32 i;
    RpTriStripPolygon *polygon;
    RwUInt32 numStripEdges;

    _rpTriStripTunnelEdges(tunnel);

    for (i = 0; i <= tunnel->length; i++)
    {
        polygon = tunnel->polygons[i];
        numStripEdges = _rpTriStripPolygonNumStripEdges(polygon);

        if (polygon->inEndLink.next)
        {
            if (numStripEdges > 1)
            {
                rwLinkListRemoveLLLink(&polygon->inEndLink);
                rwLLLinkInitialize(&polygon->inEndLink);
            }
        }
        else if (numStripEdges < 2)
        {
            rwLinkListAddLLLink(&mesh->polygonEndList, &polygon->inEndLink);
        }
    }
}

static RwBool _rpTriStripTunnelCheckStrips(_rpTriStripTunnel *tunnel)
{
    RpTriStripPolygon *curr, *polygon, *next, *temp;
    RwUInt32 i;

    for (i = 0; i < tunnel->length; i += 2)
    {
        polygon = tunnel->polygons[i];
        curr = tunnel->polygons[i + 1];
        next = RpTriStripPolygonFollowStrip(curr, polygon);

        while (next && polygon != next)
        {
            temp = RpTriStripPolygonFollowStrip(next, curr);
            curr = next;
            next = temp;
        }

        if (next)
        {
            return FALSE;
        }
    }

    return TRUE;
}

static RwUInt32 _rpTriStripTunnelCost(_rpTriStripTunnel *tunnel, RpTriStripTunnelData *tunnelData)
{
    static RwUInt32 testFrame = 1;
    RwUInt32 i;
    RwUInt32 cost;
    RpTriStripPolygon *polygon, *next, *next2;

    cost = 0;
    for (i = 0; i <= tunnel->length; i++)
    {
        polygon = tunnel->polygons[i];
        if (testFrame != polygon->testFrame)
        {
            next = RpTriStripPolygonFollowStrip(polygon, NULL);
            while (next)
            {
                next2 = RpTriStripPolygonFollowStrip(next, polygon);
                polygon = next;
                next = next2;
            }

            cost += tunnelData->costCB(polygon, testFrame, tunnelData->data);
        }
    }

    testFrame++;

    return cost;
}

static RwBool _rpTriStripTunnelValid(_rpTriStripTunnel *tunnel, RpTriStripTunnelData *tunnelData)
{
    RwBool result;

    if ((tunnel->length & 1) && !tunnel->polygons[tunnel->length]->inEndLink.next)
    {
        return FALSE;
    }

    _rpTriStripTunnelEdges(tunnel);
    result = _rpTriStripTunnelCheckStrips(tunnel);

    if (!result || tunnel->length < 2)
    {
        _rpTriStripTunnelEdges(tunnel);
    }
    else
    {
        RwUInt32 oldCost, newCost;

        newCost = _rpTriStripTunnelCost(tunnel, tunnelData);
        _rpTriStripTunnelEdges(tunnel);
        oldCost = _rpTriStripTunnelCost(tunnel, tunnelData);

        result = oldCost > newCost;
    }

    return result;
}

static RwBool _rpTriStripTunnelFind(_rpTriStripTunnel *tunnel, RpTriStripTunnelData *tunnelData,
                                    _rpTriStripTunnelStack *stack)
{
    _rpTriStripTunnelStack *top;
    RpTriStripPolygon *polygon;
    RpTriStripEdge *edge;
    RwBool strip;
    RwUInt32 i, j;

    top = stack;
    for (i = 0; i < tunnel->polygons[0]->numEdges; i++)
    {
        edge = tunnel->polygons[0]->edges[i];

        if (!edge->strip)
        {
            polygon = tunnel->polygons[0] == edge->poly1 ? edge->poly2 : edge->poly1;

            if (polygon)
            {
                top->edge = edge;
                top->polygon = polygon;
                top->length = 1;
                top++;
            }
        }
    }

    while (stack < top)
    {
        top--;

        tunnel->length = top->length;
        tunnel->edges[tunnel->length - 1] = top->edge;
        tunnel->polygons[tunnel->length] = top->polygon;
        strip = tunnel->length & 1;

        if (_rpTriStripTunnelValid(tunnel, tunnelData))
        {
            return TRUE;
        }

        if (tunnel->length < tunnel->maxLength)
        {
            polygon = tunnel->polygons[tunnel->length];
            for (i = 0; i < polygon->numEdges; i++)
            {
                edge = polygon->edges[i];

                if (strip == edge->strip && edge != tunnel->edges[tunnel->length - 1])
                {
                    top->polygon = polygon == edge->poly1 ? edge->poly2 : edge->poly1;

                    if (top->polygon)
                    {
                        for (j = 0; j <= tunnel->length; j++)
                        {
                            if (top->polygon == tunnel->polygons[j])
                            {
                                break;
                            }
                        }

                        if (j > tunnel->length)
                        {
                            top->length = tunnel->length + 1;
                            top->edge = edge;
                            top++;
                        }
                    }
                }
            }
        }
    }

    return FALSE;
}

static RwBool _rpTriStripPolygonWindingCorrect(RpTriStripPolygon *polygon, RxVertexIndex index1, RxVertexIndex index2,
                                               RwUInt32 winding)
{
    RwUInt32 i;

    for (i = 0; i < polygon->numEdges; i++)
    {
        if (index1 == polygon->vertIndex[i])
        {
            break;
        }
    }

    if (index2 == polygon->vertIndex[(i + 1) % polygon->numEdges])
    {
        return (winding == 1);
    }

    return (winding == 2);
}

static RwBool _rpTriStripPolygonStripIndex(RpTriStripPolygon *polygon, RxVertexIndex index1, RxVertexIndex index2,
                                           RxVertexIndex index3, RxVertexIndex *index)
{
    RwUInt32 i;
    RwBool tristrip = FALSE;

    *index = index1;
    for (i = 0; i < polygon->numEdges; i++)
    {
        if (index1 == polygon->vertIndex[i] || index2 == polygon->vertIndex[i] || index3 == polygon->vertIndex[i])
        {
            if (index2 == polygon->vertIndex[i])
            {
                tristrip = TRUE;
            }
        }
        else
        {
            *index = polygon->vertIndex[i];
        }
    }

    return tristrip;
}

static RwUInt32 _rpTriStripPolygonSharedVertices(RpTriStripPolygon *polygon1, RpTriStripPolygon *polygon2)
{
    RwUInt32 numShared = 0;
    RwUInt32 i, j;

    for (i = 0; i < polygon1->numEdges; i++)
    {
        for (j = 0; j < polygon2->numEdges; j++)
        {
            if (polygon1->vertIndex[i] == polygon2->vertIndex[j])
            {
                numShared++;
                break;
            }
        }
    }

    return numShared;
}

static RwUInt32 _rpTriStripPolygonAdjCount(RpTriStripPolygon *polygon)
{
    RwUInt32 i;
    RwUInt32 adj = 0;

    for (i = 0; i < polygon->numEdges; i++)
    {
        RpTriStripEdge *edge = polygon->edges[i];

        if ((edge->poly1 && polygon != edge->poly1 && edge->poly1->inFreeLink.next) ||
            (edge->poly2 && polygon != edge->poly2 && edge->poly2->inFreeLink.next))
        {
            adj++;
        }
    }

    return adj;
}

static RpTriStripEdge *_rpTriStripEdgeFindNext(RpTriStripEdge *edge, RpTriStripPolygon *polygon,
                                               RxVertexIndex otherIndex, RwUInt32 testFrame)
{
    RwUInt32 i;
    RpTriStripEdge *testEdge;
    RpTriStripPolygon *testPolygon;

    for (i = 0; i < 3; i++)
    {
        testEdge = polygon->edges[i];
        if (edge != testEdge && otherIndex != testEdge->vert1 && otherIndex != testEdge->vert2)
        {
            testPolygon = polygon == testEdge->poly1 ? testEdge->poly2 : testEdge->poly1;
            if (testPolygon && testFrame != testPolygon->testFrame && testPolygon->inFreeLink.next)
            {
                break;
            }
        }
    }

    if (i != 3)
    {
        return testEdge;
    }

    for (i = 0; i < 3; i++)
    {
        testEdge = polygon->edges[i];
        if (edge != testEdge)
        {
            testPolygon = polygon == testEdge->poly1 ? testEdge->poly2 : testEdge->poly1;
            if (testPolygon && testFrame != testPolygon->testFrame && testPolygon->inFreeLink.next)
            {
                break;
            }
        }
    }

    if (i == 3)
    {
        testEdge = NULL;
    }

    return testEdge;
}

static RpTriStripMesh *_rpTriStripMeshCreate(RpBuildMeshTriangle **triangles, RwUInt32 numTriangles)
{
    RwUInt32 i, j;
    RpTriStripMesh *mesh;
    RpTriStripEdge *edge, *testEdge;
    RpTriStripPolygon *poly;
    _rpTriStripVertex *vertices;
    _rpTriStripEdge *edges, *nextEdge;
    RwUInt32 numVertices;

    numVertices = 0;
    for (i = 0; i < numTriangles; i++)
    {
        for (j = 0; j < 3; j++)
        {

            if (triangles[i]->vertIndex[j] > numVertices)
            {
                numVertices = triangles[i]->vertIndex[j];
            }
        }
    }

    ++numVertices;
    vertices = (_rpTriStripVertex *)RwMalloc(numVertices * sizeof(_rpTriStripVertex),
                                             rwMEMHINTDUR_FUNCTION | rwID_MESHMODULE);
    if (!vertices) return NULL;
    for (i = 0; i < numVertices; i++)
    {
        rwLinkListInitialize(&vertices[i].triangleList);
    }

    edges = (_rpTriStripEdge *)RwMalloc(numTriangles * 3 * sizeof(_rpTriStripEdge),
                                        rwMEMHINTDUR_FUNCTION | rwID_MESHMODULE);

    if (!edges) { RwFree(vertices); return NULL; }
    nextEdge = edges;

    mesh = (RpTriStripMesh *)RwMalloc(
        sizeof(RpTriStripMesh) + numTriangles * (sizeof(RpTriStripPolygon) + 3 * sizeof(RpTriStripEdge)),
        rwMEMHINTDUR_EVENT | rwID_MESHMODULE);
    if (!mesh) { RwFree(edges); RwFree(vertices); return NULL; }
    mesh->numPolygons = numTriangles;
    rwLinkListInitialize(&mesh->polygonEndList);
    rwLinkListInitialize(&mesh->polygonFreeList);
    rwLinkListInitialize(&mesh->polygonUsedList);
    rwLinkListInitialize(&mesh->edgeFreeList);
    rwLinkListInitialize(&mesh->edgeUsedList);

    poly = (RpTriStripPolygon *)(mesh + 1);
    edge = (RpTriStripEdge *)(poly + numTriangles);

    for (i = 0; i < numTriangles; i++)
    {
        poly->vertIndex[0] = triangles[i]->vertIndex[0];
        poly->vertIndex[1] = triangles[i]->vertIndex[1];
        poly->vertIndex[2] = triangles[i]->vertIndex[2];

        rwLinkListAddLLLink(&mesh->polygonUsedList, &poly->inUsedLink);
        rwLinkListAddLLLink(&mesh->polygonEndList, &poly->inEndLink);
        poly->numEdges = 3;
        poly->testFrame = 0;

        for (j = 0; j < 3; j++)
        {
            RxVertexIndex index1, index2;
            _rpTriStripVertex *vertex;
            RwLLLink *curr, *end;

            index1 = poly->vertIndex[j];
            index2 = poly->vertIndex[(j + 1) % 3];
            if (index1 > index2)
            {
                RxVertexIndex temp = index1;

                index1 = index2;
                index2 = temp;
            }
            vertex = &vertices[index1];

            curr = rwLinkListGetFirstLLLink(&vertex->triangleList);
            end = rwLinkListGetTerminator(&vertex->triangleList);
            while (curr != end)
            {
                testEdge = rwLLLinkGetData(curr, _rpTriStripEdge, inVertexLink)->edge;
                if (index2 == testEdge->vert2 && NULL == testEdge->poly2 &&
                    2 == _rpTriStripPolygonSharedVertices(poly, testEdge->poly1))
                {
                    break;
                }
                curr = rwLLLinkGetNext(curr);
            }

            if (curr != end)
            {
                poly->edges[j] = testEdge;
                testEdge->poly2 = poly;
            }
            else
            {
                rwLinkListAddLLLink(&mesh->edgeUsedList, &edge->inUsedLink);
                poly->edges[j] = edge;
                edge->poly1 = poly;
                edge->poly2 = NULL;
                edge->vert1 = index1;
                edge->vert2 = index2;
                edge->strip = FALSE;

                nextEdge->edge = edge;
                rwLinkListAddLLLink(&vertex->triangleList, &nextEdge->inVertexLink);
                nextEdge++;
                edge++;
            }
        }

        poly++;
    }

    RwFree(edges);
    RwFree(vertices);

    return mesh;
}

static void _rpTriStripGetStrip(RwLLLink *link, RpTriStripPolygon **polygon1, RpTriStripPolygon **polygon2,
                                RpTriStripPolygon **polygon3, RxVertexIndex *index1, RxVertexIndex *index2,
                                RxVertexIndex *index3)
{
    *polygon1 = rwLLLinkGetData(link, RpTriStripPolygon, inEndLink);
    *polygon2 = RpTriStripPolygonFollowStrip(*polygon1, NULL);
    if (!*polygon2)
    {
        *index1 = (*polygon1)->vertIndex[0];
        *index2 = (*polygon1)->vertIndex[1];
        *index3 = (*polygon1)->vertIndex[2];
        *polygon3 = NULL;
    }
    else
    {
        *polygon3 = RpTriStripPolygonFollowStrip(*polygon2, *polygon1);
        if (!*polygon3)
        {
            *index3 = _rpTriStripPolygonSharedVertex2(*polygon1, *polygon2);
        }
        else
        {
            *index3 = _rpTriStripPolygonSharedVertex3(*polygon1, *polygon2, *polygon3);
        }

        *index2 = _rpTriStripPolygonOtherSharedVertex2(*polygon1, *polygon2, *index3);

        *index1 = _rpTriStripPolygonOtherVertex(*polygon1, *index2, *index3);
    }
}

static void _rpTriStripMeshCreateOutput(RpTriStripMesh *inMesh, RpMesh *outMesh, RpTriStripData *data)
{
    RwLLLink *curr, *end;
    RpTriStripPolygon *polygon1, *polygon2, *polygon3;
    RwUInt32 winding;
    RxVertexIndex *indices;
    RxVertexIndex index1, index2, index3;
    RxVertexIndex index, testIndex;

    winding = data->ignoreWinding ? 0 : 1;
    indices = outMesh->indices;
    curr = end = rwLinkListGetTerminator(&inMesh->polygonEndList);

    for (;;)
    {
        if (curr == end)
        {
            for (curr = rwLinkListGetFirstLLLink(&inMesh->polygonEndList); curr != end; curr = rwLLLinkGetNext(curr))
            {
                _rpTriStripGetStrip(curr, &polygon1, &polygon2, &polygon3, &index1, &index2, &index3);
                if (!winding || _rpTriStripPolygonWindingCorrect(polygon1, index1, index2, winding))
                {
                    if (winding)
                    {
                        winding ^= TRISTRIPWINDINGSWAP;
                    }

                    if (indices != outMesh->indices)
                    {
                        indices[0] = indices[-1];
                        indices[1] = index1;
                        indices += 2;
                    }

                    break;
                }
            }
        }

        if (curr == end)
        {
            curr = rwLinkListGetFirstLLLink(&inMesh->polygonEndList);
            if (curr == end)
            {
                break;
            }

            _rpTriStripGetStrip(curr, &polygon1, &polygon2, &polygon3, &index1, &index2, &index3);
            if (indices != outMesh->indices)
            {
                indices[0] = indices[-1];
                indices[1] = index1;
                indices += 2;
            }
            *indices++ = index1;
        }

        *indices++ = index1;
        *indices++ = index2;
        *indices++ = index3;

        while (NULL != polygon2)
        {
            polygon1 = polygon2;
            polygon2 = polygon3;
            polygon3 = polygon2 ? RpTriStripPolygonFollowStrip(polygon2, polygon1) : NULL;

            if (polygon1->inEndLink.next)
            {
                rwLinkListRemoveLLLink(&polygon1->inEndLink);
                rwLLLinkInitialize(&polygon1->inEndLink);
            }

            if (_rpTriStripPolygonStripIndex(polygon1, indices[-3], indices[-2], indices[-1], &index))
            {
                if (winding)
                {
                    if (_rpTriStripPolygonWindingCorrect(polygon1, indices[-2], indices[-1], winding))
                    {
                        winding ^= TRISTRIPWINDINGSWAP;
                    }
                    else
                    {
                        indices[0] = indices[-2];
                        indices[1] = indices[-2];
                        indices[2] = indices[-1];
                        indices += 3;
                    }
                }
                *indices++ = index;
            }
            else if (NULL == polygon2 ||
                     _rpTriStripPolygonStripIndex(polygon2, indices[-3], indices[-1], index, &testIndex))
            {
                indices[0] = indices[-1];
                indices[-1] = indices[-3];
                indices++;
                if (winding)
                {
                    if (!_rpTriStripPolygonWindingCorrect(polygon1, indices[-2], indices[-1],
                                                          winding ^ TRISTRIPWINDINGSWAP))
                    {
                        indices[1] = indices[-2];
                        indices[2] = indices[-1];
                        indices[0] = indices[-1];
                        indices[-2] = indices[-1];
                        indices += 3;
                        winding ^= TRISTRIPWINDINGSWAP;
                    }
                }
                *indices++ = index;
            }
            else if (NULL == polygon3 ||
                     _rpTriStripPolygonStripIndex(polygon3, indices[-3], index, testIndex, &testIndex))
            {
                index1 = indices[-3];
                *indices = indices[-1];
                indices++;
                if (winding)
                {
                    if (_rpTriStripPolygonWindingCorrect(polygon1, indices[-1], index1, winding))
                    {
                        winding ^= TRISTRIPWINDINGSWAP;
                    }
                    else
                    {
                        *indices = indices[-1];
                        indices++;
                    }
                }
                *indices++ = index1;
                *indices++ = index;
            }
            else
            {
                index1 = indices[-3];
                *indices = indices[-1];
                indices++;
                if (winding)
                {
                    if (_rpTriStripPolygonWindingCorrect(polygon1, indices[-1], index, winding))
                    {
                        winding ^= TRISTRIPWINDINGSWAP;
                    }
                    else
                    {
                        *indices = indices[-1];
                        indices++;
                    }
                }
                *indices++ = index;
                *indices++ = index1;
            }
        }

        rwLinkListRemoveLLLink(curr);
        rwLLLinkInitialize(curr);

        for (curr = rwLinkListGetFirstLLLink(&inMesh->polygonEndList); curr != end; curr = rwLLLinkGetNext(curr))
        {
            _rpTriStripGetStrip(curr, &polygon1, &polygon2, &polygon3, &index1, &index2, &index3);
            if (index1 == indices[-1])
            {
                if (!winding || _rpTriStripPolygonWindingCorrect(polygon1, index1, index2, winding))
                {
                    if (winding)
                    {
                        winding ^= TRISTRIPWINDINGSWAP;
                    }

                    break;
                }
            }
        }

        if (winding && curr == end)
        {
            for (curr = rwLinkListGetFirstLLLink(&inMesh->polygonEndList); curr != end; curr = rwLLLinkGetNext(curr))
            {
                _rpTriStripGetStrip(curr, &polygon1, &polygon2, &polygon3, &index1, &index2, &index3);
                if (index1 == indices[-1])
                {
                    *indices++ = index1;
                    break;
                }
            }
        }

        if (curr == end)
        {
            for (curr = rwLinkListGetFirstLLLink(&inMesh->polygonEndList); curr != end; curr = rwLLLinkGetNext(curr))
            {
                _rpTriStripGetStrip(curr, &polygon1, &polygon2, &polygon3, &index1, &index2, &index3);
                if (index1 == indices[-2])
                {
                    if (!winding ||
                        _rpTriStripPolygonWindingCorrect(polygon1, index1, index2, winding ^ TRISTRIPWINDINGSWAP))
                    {
                        *indices++ = index1;
                        break;
                    }
                }

                if (index2 == indices[-1])
                {
                    if (!winding ||
                        _rpTriStripPolygonWindingCorrect(polygon1, index1, index2, winding ^ TRISTRIPWINDINGSWAP))
                    {
                        *indices++ = index2;
                        break;
                    }
                }
            }
        }

        if (winding && curr == end)
        {
            for (curr = rwLinkListGetFirstLLLink(&inMesh->polygonEndList); curr != end; curr = rwLLLinkGetNext(curr))
            {
                _rpTriStripGetStrip(curr, &polygon1, &polygon2, &polygon3, &index1, &index2, &index3);
                if (index1 == indices[-2])
                {
                    winding ^= TRISTRIPWINDINGSWAP;
                    *indices++ = index1;
                    *indices++ = index1;
                    break;
                }

                if (index2 == indices[-1])
                {
                    winding ^= TRISTRIPWINDINGSWAP;
                    *indices++ = index2;
                    *indices++ = index2;
                    break;
                }
            }
        }
    }

    outMesh->numIndices = (RwUInt32)(indices - outMesh->indices);
}

ABI RwUInt32 RpTriStripDefaultCost(RpTriStripPolygon *startPolygon, RwUInt32 testFrame, void *data)
{
    RwUInt32 cost;
    RpTriStripPolygon *polygon, *next, *next2, *next3;
    RwUInt32 beforeFan, afterFan;

    cost = TRISTRIPCOSTBASE;
    beforeFan = 1;
    afterFan = 0;

    polygon = startPolygon;
    polygon->testFrame = testFrame;
    next = RpTriStripPolygonFollowStrip(polygon, NULL);
    if (next)
    {
        next->testFrame = testFrame;
        next2 = RpTriStripPolygonFollowStrip(next, polygon);
        if (next2)
        {
            next2->testFrame = testFrame;
            next3 = RpTriStripPolygonFollowStrip(next2, next);
        }
        else
        {
            next3 = NULL;
        }
    }
    else
    {
        next2 = NULL;
        next3 = NULL;
    }

    while (next3)
    {
        next3->testFrame = testFrame;
        if (_rpTriStripPolygonSharedVertex4(polygon, next, next2, next3))
        {
            cost += TRISTRIPCOSTFAN;
            afterFan = 1;
        }
        else if (afterFan)
        {
            afterFan++;
        }
        else
        {
            beforeFan++;
        }

        polygon = next;
        next = next2;
        next2 = next3;
        next3 = RpTriStripPolygonFollowStrip(next2, next);
    }

    return cost + RwMin(afterFan, beforeFan);
}

ABI RpTriStripMesh *RpTriStripMeshTunnel(RpTriStripMesh *mesh, void *data)
{
    RpTriStripTunnelData *tunnelData;
    _rpTriStripTunnel *tunnel;
    RwLLLink *curr, *end;
    _rpTriStripTunnelStack *stack;
    RwUInt32 numTunnels;
    RwReal coeff;
    RwReal minCoeff;

    tunnelData = (RpTriStripTunnelData *)data;
    if (tunnelData->lengthLimit)
    {
        tunnel = (_rpTriStripTunnel *)RwMalloc(sizeof(_rpTriStripTunnel) +
                                                   tunnelData->lengthLimit * sizeof(RpTriStripEdge *) +
                                                   (tunnelData->lengthLimit + 1) * sizeof(RpTriStripPolygon *),
                                               rwMEMHINTDUR_FUNCTION | rwID_MESHMODULE);
        if (!tunnel) return NULL;
        tunnel->edges = (RpTriStripEdge **)(tunnel + 1);
        tunnel->polygons = (RpTriStripPolygon **)(tunnel->edges + tunnelData->lengthLimit);
        tunnel->length = 0;
        tunnel->maxLength = 1;
        stack = (_rpTriStripTunnelStack *)RwMalloc(3 * tunnelData->lengthLimit * sizeof(_rpTriStripTunnelStack),
                                                   rwMEMHINTDUR_FUNCTION | rwID_MESHMODULE);

        if (!stack) { RwFree(tunnel); return NULL; }
        numTunnels = 0;
        coeff = 0.0f;
        minCoeff = (RwReal)pow(0.001f, tunnelData->quality);
        for (;;)
        {
            curr = rwLinkListGetFirstLLLink(&mesh->polygonEndList);
            end = rwLinkListGetTerminator(&mesh->polygonEndList);
            while (curr != end)
            {
                tunnel->polygons[0] = rwLLLinkGetData(curr, RpTriStripPolygon, inEndLink);
                if (_rpTriStripTunnelFind(tunnel, tunnelData, stack))
                {
                    break;
                }
                curr = rwLLLinkGetNext(curr);
            }

            if (curr == end)
            {
                coeff = coeff * 0.5f + (RwReal)numTunnels / (RwReal)mesh->numPolygons;
                tunnel->maxLength++;
                numTunnels = 0;
                if ((coeff < minCoeff) || tunnel->maxLength >= tunnelData->lengthLimit)
                {
                    break;
                }
            }
            else
            {
                _rpTriStripMeshComplementTunnel(mesh, tunnel);
                tunnel->length = 0;
                numTunnels++;
            }
        }

        RwFree(stack);
        RwFree(tunnel);
    }

    return mesh;
}

ABI RpTriStripMesh *RpTriStripMeshQuick(RpTriStripMesh *mesh, void *data)
{
    RwLLLink *end, *curr;
    RwLinkList adjList[TRISTRIPNUMBINS];
    RwUInt32 i, j;
    RpTriStripPolygon *polygon;
    RwUInt32 bestLength, bestDir;
    RwUInt32 testFrame;

    rwLinkListInitialize(&adjList[0]);
    rwLinkListInitialize(&adjList[1]);
    rwLinkListInitialize(&adjList[2]);
    rwLinkListInitialize(&adjList[3]);

    curr = rwLinkListGetFirstLLLink(&mesh->polygonUsedList);
    end = rwLinkListGetTerminator(&mesh->polygonUsedList);
    while (curr != end)
    {
        RwUInt32 adj;
        RpTriStripEdge *edge;

        polygon = rwLLLinkGetData(curr, RpTriStripPolygon, inUsedLink);
        adj = 0;
        for (i = 0; i < polygon->numEdges; i++)
        {
            edge = polygon->edges[i];

            if ((NULL != edge->poly1 && polygon != edge->poly1) || (NULL != edge->poly2 && polygon != edge->poly2))
            {
                adj++;
            }
        }

        rwLinkListAddLLLink(&adjList[adj], &polygon->inFreeLink);
        curr = rwLLLinkGetNext(curr);
    }

    testFrame = 0;

    i = 0;
    while (i < TRISTRIPNUMBINS)
    {
        curr = rwLinkListGetFirstLLLink(&adjList[i]);
        end = rwLinkListGetTerminator(&adjList[i]);

        if (curr != end)
        {
            RpTriStripEdge *edge, *next;
            RpTriStripPolygon *test;
            RxVertexIndex oldIndex;

            bestLength = 0;
            bestDir = 0;
            polygon = rwLLLinkGetData(curr, RpTriStripPolygon, inFreeLink);

            for (j = 0; j < 6; j++)
            {
                RwUInt32 length;

                length = 1;
                edge = polygon->edges[j % 3];
                test = polygon == edge->poly1 ? edge->poly2 : edge->poly1;
                if (test != NULL && rwLLLinkAttached(&test->inFreeLink))
                {
                    oldIndex = j < 3 ? edge->vert1 : edge->vert2;
                    testFrame++;
                    if (!testFrame)
                    {
                        testFrame = 1;
                    }
                    polygon->testFrame = testFrame;

                    while (test != NULL && testFrame != test->testFrame)
                    {
                        test->testFrame = testFrame;
                        length++;

                        next = _rpTriStripEdgeFindNext(edge, test, oldIndex, testFrame);

                        if (next)
                        {
                            if (edge->vert1 == next->vert1 || edge->vert1 == next->vert2)
                            {
                                oldIndex = edge->vert1;
                            }
                            else
                            {
                                oldIndex = edge->vert2;
                            }

                            edge = next;
                            test = test == edge->poly1 ? edge->poly2 : edge->poly1;
                        }
                        else
                        {
                            test = NULL;
                        }
                    }
                }

                if (length > bestLength)
                {
                    bestDir = j;
                    bestLength = length;
                }
            }

            rwLinkListRemoveLLLink(&polygon->inFreeLink);
            rwLLLinkInitialize(&polygon->inFreeLink);

            edge = polygon->edges[bestDir % 3];
            test = polygon == edge->poly1 ? edge->poly2 : edge->poly1;
            if (test != NULL && rwLLLinkAttached(&test->inFreeLink))
            {
                oldIndex = bestDir < 3 ? edge->vert1 : edge->vert2;

                while (test != NULL && 0 != test->testFrame)
                {
                    edge->strip = TRUE;
                    test->testFrame = 0;

                    rwLinkListRemoveLLLink(&test->inFreeLink);
                    rwLLLinkInitialize(&test->inFreeLink);

                    next = _rpTriStripEdgeFindNext(edge, test, oldIndex, 0);

                    if (next)
                    {
                        if (edge->vert1 == next->vert1 || edge->vert1 == next->vert2)
                        {
                            oldIndex = edge->vert1;
                        }
                        else
                        {
                            oldIndex = edge->vert2;
                        }

                        edge = next;
                        rwLinkListRemoveLLLink(&test->inEndLink);
                        rwLLLinkInitialize(&test->inEndLink);
                        test = test == edge->poly1 ? edge->poly2 : edge->poly1;
                    }
                    else
                    {
                        test = NULL;
                    }
                }
            }

            {
                RpTriStripPolygon *prev, *curr, *next;

                curr = polygon;
                prev = NULL;
                next = RpTriStripPolygonFollowStrip(curr, prev);
                while (next)
                {
                    prev = curr;
                    curr = next;
                    next = RpTriStripPolygonFollowStrip(curr, prev);
                }

                while (curr)
                {
                    for (j = 0; j < 3; j++)
                    {
                        RpTriStripPolygon *temp;

                        temp = curr == curr->edges[j]->poly1 ? curr->edges[j]->poly2 : curr->edges[j]->poly1;
                        if (temp != NULL && rwLLLinkAttached(&temp->inFreeLink))
                        {
                            rwLinkListRemoveLLLink(&temp->inFreeLink);
                            rwLLLinkInitialize(&temp->inFreeLink);
                            rwLinkListAddLLLink(&adjList[_rpTriStripPolygonAdjCount(temp)], &temp->inFreeLink);
                        }
                    }

                    next = curr;
                    curr = prev;
                    prev = curr ? RpTriStripPolygonFollowStrip(curr, next) : NULL;
                }
            }

            i = 0;
        }
        else
        {
            i++;
        }
    }

    return mesh;
}

ABI RpTriStripPolygon *RpTriStripPolygonFollowStrip(RpTriStripPolygon *curr, RpTriStripPolygon *prev)
{
    RwUInt32 i;
    RpTriStripPolygon *next = NULL;

    for (i = 0; i < curr->numEdges; i++)
    {
        if (curr->edges[i]->strip && prev != curr->edges[i]->poly1 && prev != curr->edges[i]->poly2)
        {
            next = curr == curr->edges[i]->poly1 ? curr->edges[i]->poly2 : curr->edges[i]->poly1;
            break;
        }
    }

    return next;
}


static int translucent(const RpMaterial *m)
{
    if (!m) return 0;
    if (m->color.alpha != 255) return 1;
    if (!m->texture || !m->texture->raster) return 0;
    int f = RwRasterGetFormat(m->texture->raster) & rwRASTERFORMATPIXELFORMATMASK;
    return f == rwRASTERFORMAT1555 || f == rwRASTERFORMAT4444 || f == rwRASTERFORMAT8888;
}
static int order(const void *left, const void *right)
{
    const RpBuildMeshTriangle *a = *(RpBuildMeshTriangle *const *)left;
    const RpBuildMeshTriangle *b = *(RpBuildMeshTriangle *const *)right;
    if (a->material != b->material) {
        int diff = translucent(a->material) - translucent(b->material);
        if (diff) return diff;
        if (a->rasterIndex != b->rasterIndex) return a->rasterIndex - b->rasterIndex;
        if (a->pipelineIndex != b->pipelineIndex) return a->pipelineIndex - b->pipelineIndex;
        if (a->textureIndex != b->textureIndex) return a->textureIndex - b->textureIndex;
        if (a->matIndex != b->matIndex) return a->matIndex - b->matIndex;
    }
    return (a > b) - (a < b);
}
/* Keep input order within a draw. Extend a shared edge in place when its
 * parity matches; otherwise join with degenerate triangles only. */
static void appendStrip(RpMesh *m, const RwUInt16 v[3], RwBool ignore)
{
    RxVertexIndex *p = m->indices;
    RwUInt32 n = m->numIndices;
    if (n) {
        RxVertexIndex a = p[n-2+(n&1)], b = p[n-1-(n&1)];
        for (unsigned i = 0; i < 3; ++i) {
            if ((a == v[i] && b == v[(i+1)%3]) || (ignore && b == v[i] && a == v[(i+1)%3])) {
                p[n] = v[(i+2)%3];
                m->numIndices = n+1;
                return;
            }
        }
        p[n] = p[n-1];
        ++n;
        p[n++] = v[0];
        if (!ignore && (n & 1)) p[n++] = v[0];
    }
    memcpy(p+n, v, 3*sizeof(*p));
    m->numIndices = n+3;
}
enum Format { LIST, SEPARATE, STRIP, GRAPH };
static RpMeshHeader *build(RpBuildMesh *b, enum Format format, RwBool ignore, RpTriStripData *options)
{
    if (!b || !b->numTriangles || !b->meshTriangles || (format == GRAPH && (!options || !options->stripCB))) return NULL;
    if (b->numTriangles > UINT32_MAX / sizeof(RpBuildMeshTriangle)) return NULL;
    RpBuildMeshTriangle **list = RwMalloc(b->numTriangles * sizeof(*list), rwMEMHINTDUR_FUNCTION | rwID_MESHMODULE);
    RpMeshHeader *h = NULL;
    if (!list) return NULL;
    unsigned count = 0;
    for (unsigned i = 0; i < b->numTriangles; ++i) {
        RpBuildMeshTriangle *t = b->meshTriangles+i;
        const RwUInt16 *v = t->vertIndex;
        if (format == GRAPH && (v[0] == v[1] || v[1] == v[2] || v[2] == v[0])) continue;
        list[count++] = t;
    }
    if (format != SEPARATE) qsort(list, count, sizeof(*list), order);
    unsigned groups = 0;
    for (unsigned i = 0; i < count; ++i)
        groups += !i || format == SEPARATE || list[i-1]->material != list[i]->material;
    uint64_t bytes = sizeof(*h) + groups * sizeof(RpMesh) + (uint64_t)count * sizeof(RxVertexIndex) * (format < STRIP ? 3 : 6);
    if (groups > UINT16_MAX || bytes > UINT32_MAX) goto done;
    h = _rpMeshHeaderCreate(bytes);
    if (!h) goto done;
    *h = (RpMeshHeader){format == LIST ? 0 : rpMESHHEADERTRISTRIP, groups, 0, 0, 0};
    RpMesh *out = (RpMesh *)(h+1);
    RxVertexIndex *dst = (RxVertexIndex *)(out+groups);
    for (unsigned first = 0; first < count; ++out) {
        unsigned end = first+1;
        if (format != SEPARATE) while (end < count && list[end]->material == list[first]->material) ++end;
        *out = (RpMesh){dst, 0, list[first]->material};
        if (format == GRAPH) {
            RpTriStripMesh *graph = _rpTriStripMeshCreate(list+first, end-first);
            if (!graph || !options->stripCB(graph, options->data)) {
                if (graph) RwFree(graph);
                _rpMeshHeaderDestroy(h);
                h = NULL;
                goto done;
            }
            _rpTriStripMeshCreateOutput(graph, out, options);
            RwFree(graph);
        } else for (unsigned i = first; i < end; ++i) {
            if (format == STRIP) appendStrip(out, list[i]->vertIndex, ignore);
            else {
                memcpy(dst + out->numIndices, list[i]->vertIndex, 3 * sizeof(*dst));
                out->numIndices += 3;
            }
        }
        dst += out->numIndices;
        h->totalIndicesInMesh += out->numIndices;
        first = end;
    }
    h->serialNum = _rpMeshGetNextSerialNumber();
done:
    RwFree(list);
    return h;
}
static RpTriStripMesh *tunnel(RpTriStripMesh *mesh, void *data)
{
    RpTriStripTunnelData opts = {1.0f, 8, RpTriStripDefaultCost, NULL};
    return RpTriStripMeshQuick(mesh, NULL) ? RpTriStripMeshTunnel(mesh, &opts) : NULL;
}
static RpMeshHeader *graphStrip(RpBuildMesh *m, RwBool ignore, RwBool exhaustive)
{
    RpTriStripData opts = {ignore, exhaustive ? tunnel : RpTriStripMeshQuick, NULL};
    return build(m, GRAPH, ignore, &opts);
}
ABI RpMeshHeader *_rpTriListMeshGenerate(RpBuildMesh *m, void *data) { return build(m, LIST, FALSE, NULL); }
ABI RpMeshHeader *RpBuildMeshGenerateTrivialTriStrip(RpBuildMesh *m, void *data) { return build(m, SEPARATE, FALSE, NULL); }
ABI RpMeshHeader *RpBuildMeshGenerateDefaultTriStrip(RpBuildMesh *m, void *data) { return build(m, STRIP, FALSE, NULL); }
ABI RpMeshHeader *RpBuildMeshGenerateDefaultIgnoreWindingTriStrip(RpBuildMesh *m, void *data) { return build(m, STRIP, TRUE, NULL); }
ABI RpMeshHeader *RpBuildMeshGeneratePreprocessTriStrip(RpBuildMesh *m, void *data) { return graphStrip(m, FALSE, FALSE); }
ABI RpMeshHeader *RpBuildMeshGeneratePreprocessIgnoreWindingTriStrip(RpBuildMesh *m, void *data) { return graphStrip(m, TRUE, FALSE); }
ABI RpMeshHeader *RpBuildMeshGenerateExhaustiveTriStrip(RpBuildMesh *m, void *data) { return graphStrip(m, FALSE, TRUE); }
ABI RpMeshHeader *RpBuildMeshGenerateExhaustiveIgnoreWindingTriStrip(RpBuildMesh *m, void *data) { return graphStrip(m, TRUE, TRUE); }
ABI RpMeshHeader *RpBuildMeshGenerateTriStrip(RpBuildMesh *m, void *data) { return build(m, GRAPH, FALSE, data); }
