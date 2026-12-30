/**********************************************************************
 *<
        FILE: Sector.Cpp

        DESCRIPTION:  Sector viewer implementation

        CREATED BY: Ivanov Evgeny

 *>	Copyright (c) 1998, Nival Enterntainemnt
 **********************************************************************/
#include "StdAfx.h"

#include "../OwnedRender/E2TerrainAnimation.h"
static const char LOCAL_FILE[] = __FILE__;
static uint64_t NextTerrainPhaseRevision(){static uint64_t value=1;return ++value;}

/////////////////////////////////////////////////////////////////////////////////////
#include "Terrain.h"
#include "../Formats/mapFormat.h"

#include "../Math/RandomGen.h"
#include "WorldClient.h"
#include "../Graphics/Renderer.h"
#include "../Graphics/DXGeometryProcessor.h"
#include "../dx11/RendererDX11.h"


const int N_VERT_PTILE = 9;
const int N_FACES_PTILE = 8;
const int N_SECTOR_LAYER_OFFSET = N_V_PSECTOR;

// ---------------------------- Random animated tiles table ----------------------------------

static int nRandomTileAnimsProbability[] = {
    // TERRTYPE_GRASS
    1000,
    // TERRTYPE_GROUND
    1000,
    // TERRTYPE_STONE
    1000,
    // TERRTYPE_SAND
    1000,
    // TERRTYPE_ROCK
    1000,
    // TERRTYPE_FIELD
    1000,
    // TERRTYPE_WATER
    1000,
    // TERRTYPE_ROAD
    1000,
    // TERRTYPE_UNDEFINED
    1000,
    // TERRTYPE_SNOW
    1000,
    // TERRTYPE_ICE
    1000,
    // TERRTYPE_DRYGRASS
    1000,
    // TERRTYPE_SNOWBALLS
    1000,
    // TERRTYPE_LAVA
    1000,
    // TERRTYPE_SWAMP
    5,
};

CSector::CSector()
{
    Clear();
    xyzwVertexes.SetSize((N_V_PSECTOR * 3) / 4);
    xyzwVertexesTransformed.SetSize(xyzwVertexes.GetSize());
    clips.SetSize(xyzwVertexes.GetSize());
}

CSector::~CSector()
{
    Free();
}

CXYZWArray CSector::xyzwVertexes;
CXYZWArray CSector::xyzwVertexesTransformed;
CByteArray CSector::clips;

/////////////////////////////////////////////////////////////////////////////////////
BOOL CSector::IsVisible()
{
    return nClipFlag == TRV_VISIBLE_NOCLIP || nClipFlag == TRV_VISIBLE_CLIP;
}

void CSector::SetClipFlag(CRenderer *pRend)
{
    nClipFlag = pRend->CheckVisibility(boundVolume);
    if (nClipFlag == TRV_FAILED)
        nClipFlag = TRV_INVISIBLE;
    if (nClipFlag == TRV_INVISIBLE)
        return;
    for (int i = 0; i < 4; i++)
    {
        subPartClipFlags[i] = pRend->CheckVisibility(subPartBVs[i]);
        if (subPartClipFlags[i] == TRV_FAILED)
            subPartClipFlags[i] = TRV_INVISIBLE;
    }
}

void CSector::SetBorderLODsFlags()
{
    // Check border sectors LODs
    bLUHigher = bRDHigher = FALSE;
    if (nLOD == 0)
    {
        // Check up and down borders
        CSector *pSector;
        pSector = pTerrain->GetSector(nMapX, nMapY - 1, CSector::ESS_SHOWN, FALSE);
        if (pSector && pSector->nLOD == 1 && pSector->IsVisible())
            bLUHigher = TRUE;
        pSector = pTerrain->GetSector(nMapX, nMapY + 1, CSector::ESS_SHOWN, FALSE);
        if (pSector && pSector->nLOD == 1 && pSector->IsVisible())
            bRDHigher = TRUE;
    }
    if (nLOD == 1)
    {
        // Check left and right borders
        CSector *pSector;
        pSector = pTerrain->GetSector(nMapX - 1, nMapY, CSector::ESS_SHOWN, FALSE);
        if (pSector && pSector->nLOD == 2 && pSector->IsVisible())
            bLUHigher = TRUE;
        pSector = pTerrain->GetSector(nMapX + 1, nMapY, CSector::ESS_SHOWN, FALSE);
        if (pSector && pSector->nLOD == 2 && pSector->IsVisible())
            bRDHigher = TRUE;
    }
}

inline void Copy12Bytes(void *fpDst, const void *fpSrc)
{
    std::memcpy(fpDst, fpSrc, 12);
}

/////////////////////////////////////////////////////////////////////////////////////
///*
BOOL CSector::Transform(CDXGeometryProcessor *pGPU)
{
    int nXStep = (nLOD >= 1 ? 2 : 1);
    int nYStep = (nLOD >= 2 ? 2 : 1);

    for (int nSubPart = 0; nSubPart < 4; nSubPart++)
    {
        if (subPartClipFlags[nSubPart] == TRV_INVISIBLE)
            continue;
        int nIndexBase = (nSubPart / 2) * (N_V_PSECTOR_S * (N_V_PSECTOR_S / 2)) +
                         (nSubPart % 2) * (N_V_PSECTOR_S / 2);
        // Prepare arrays to transform
        SXYZW *pTr = xyzwVertexes.GetData();
        BOOL bLayerRequest = bHaveLayers;
        int nLayerOffset = 0;

    ComposeLayer:
        for (int j = 0; j <= N_V_PSECTOR_S / 2; j += nYStep)
        {
            CPlot3D *pPlot = mesh.GetData() + nIndexBase + nLayerOffset + j * N_V_PSECTOR_S;
            for (int i = 0; i <= N_V_PSECTOR_S / 2; i += nXStep)
            {
                Copy12Bytes(pTr, pPlot);
                pTr++;
                pPlot += nXStep;
            }
        }
        if (bLayerRequest)
        {
            nLayerOffset = N_V_PSECTOR;
            bLayerRequest = FALSE;
            goto ComposeLayer;
        }
        int nVToTransform = static_cast<int>(pTr - xyzwVertexes.GetData());
        // Call transformation
        subPartClipFlags[nSubPart] = pGPU->TransformVertices2Projection(
            xyzwVertexes.GetData(), xyzwVertexesTransformed.GetData(), clips.GetData(),
            nVToTransform, &subPartBVs[nSubPart]);
        if (subPartClipFlags[nSubPart] == TRV_FAILED || subPartClipFlags[nSubPart] == TRV_INVISIBLE)
        {
            subPartClipFlags[nSubPart] = TRV_INVISIBLE;
            continue;
        }
        // Fill transformed values
        pTr = xyzwVertexesTransformed.GetData();
        LPBYTE pClip = clips.GetData();
        bLayerRequest = bHaveLayers;
        nLayerOffset = 0;

    DecomposeLayer:
        for (int j = 0; j <= N_V_PSECTOR_S / 2; j += nYStep)
        {
            SLVertex3D *pVert = lVertexes.GetData() + nIndexBase + nLayerOffset + j * N_V_PSECTOR_S;
            if (subPartClipFlags[nSubPart] == TRV_VISIBLE_CLIP)
            {
                for (int i = 0; i <= N_V_PSECTOR_S / 2; i += nXStep)
                {
                    Copy128Bits(&pVert->sx, pTr);
                    pVert->clip = *pClip;

                    pTr++;
                    pClip++;
                    pVert += nXStep;
                }
            }
            else
            {
                for (int i = 0; i <= N_V_PSECTOR_S / 2; i += nXStep)
                {
                    Copy128Bits(&pVert->sx, pTr);
                    pVert->clip = 0;
                    pTr++;
                    pVert += nXStep;
                }
            }
        }
        if (bLayerRequest)
        {
            nLayerOffset = N_V_PSECTOR;
            bLayerRequest = FALSE;
            goto DecomposeLayer;
        }
    }
    return nClipFlag;
}

/////////////////////////////////////////////////////////////////////////////////////
void CSector::SetLOD(int _nLOD)
{
    assert("Wrong LOD value" && _nLOD >= 0 && _nLOD <= 2);
    nLOD = _nLOD;
}

inline int CSector::GetMatInd(int nTileIndex)
{
    int nMat = nTileIndex / nTilesPerTex;
    if (nMat >= nTextures)
        nMat = (nTileIndex - (nTextures * nTilesPerTex)) / N_TILE_IN_LONG_TEXTURES + nTextures;
    return nMat;
}

inline int CSector::GetTilePos(int nTileIndex)
{
    if (nTileIndex / nTilesPerTex < nTextures)
        return nTileIndex % nTilesPerTex;
    else
        return (nTileIndex - (nTilesPerTex * nTextures)) % N_TILE_IN_LONG_TEXTURES;
}

/////////////////////////////////////////////////////////////////////////////////////
static BOOL WrongFormat(const char *pName)
{
    return ReportError("Wrong format resource: " + CString(pName));
}

/////////////////////////////////////////////////////////////////////////////////////
// ----------------------------------- Load sector
// ---------------------------------------------------------
BOOL CSector::Load(CMappedResource *pResource, int _nMapX, int _nMapY, int _nTextures,
                   int _nTilesPerTex, char *pszBaseName, CTerrain *_pTerrain)
{
    Free();
    nMapX = _nMapX;
    nMapY = _nMapY;
    pTerrain = _pTerrain;
    nTextures = _nTextures;
    nTilesPerTex = _nTilesPerTex;

    // Get pointer to sector's data
    char pszSectorName[256];
    SSectorHeader header;
    DWORD dwSize;
    GetSectorName(nMapX, nMapY, pszBaseName, pszSectorName);
    pResourceData = pResource->GetFile(pszSectorName, &dwSize);
    if (!pResourceData)
        return ReportError("Unable to locate resource: " + CString(pszSectorName));
    if (dwSize < sizeof(header))
        return WrongFormat(pszSectorName);

    // Read sector header
    memcpy(&header, pResourceData, sizeof(header));
    pResourceData += sizeof(header);
    if (header.dwSignature != DW_SSECTORHEADER_SIGNATURE_NORMALS)
        return WrongFormat(pszSectorName);

    bHaveLayers = header.cFlags & C_SECTORLAYERED;
    bHaveLayerTiles = header.cFlags & C_SECTORLAYER_TILED;
    DWORD dwSectorSize = sizeof(header) + sizeof(SSectVert2) * N_V_PSECTOR +
                         sizeof(TILE_ID) * N_TILES_PSECTOR;
    if (bHaveLayers)
        dwSectorSize += sizeof(SSectVert2) * N_V_PSECTOR + sizeof(WORD) * N_TILES_PSECTOR;
    if (bHaveLayerTiles)
        dwSectorSize += sizeof(TILE_ID) * N_TILES_PSECTOR;
    if (dwSize != dwSectorSize)
        return WrongFormat(pszSectorName);

    // Read object tile IDs
    if (bHaveLayers)
    {
        nObjectIDs.SetSize(N_TILES_PSECTOR);
        LPBYTE pTemp = pResourceData + sizeof(SSectVert2) * N_V_PSECTOR * 2 +
                       sizeof(TILE_ID) * N_TILES_PSECTOR;
        if (bHaveLayerTiles)
            pTemp += sizeof(TILE_ID) * N_TILES_PSECTOR;
        LPWORD pwIDs = LPWORD(pTemp);
        int *pnIDs = nObjectIDs.GetData();
        for (int i = 0; i < N_TILES_PSECTOR; i++)
        {
            *pnIDs++ = (*pwIDs == TILE_UNDEF) ? -1 : int(*pwIDs);
            pwIDs++;
        }
    }
    else
        nObjectIDs.SetSize(0);

    // Read geometry
    if (bHaveLayers)
        mesh.SetSize(N_V_PSECTOR * 2);
    else
        mesh.SetSize(N_V_PSECTOR);

    LPBYTE pSector = pResourceData;
    BOOL bLayerReadReq = bHaveLayers;
    CPlot3D *pPlot = mesh.GetData();
    SSectVert2 *pVert2 = (SSectVert2 *)pSector;
    BOOL bProcessLayer = FALSE;
    int *pnObjectIDs = nObjectIDs.GetData();

ReadLayerGeometry:
    int nVertexPos = 0;
    float fpXOff = float(nMapX) * float(N_CL_PSECTOR_S) *
                   FP_CL_MP_SIZE; // координаты начала сектора
    float fpYOff = float(nMapY) * float(N_CL_PSECTOR_S) * FP_CL_MP_SIZE;
    for (int j = 0; j < N_V_PSECTOR_S; j++)
    {
        float fpIOff = fpXOff;
        for (int i = 0; i < N_V_PSECTOR_S; i++)
        {
            // set z coordinate
            pPlot->z = GetFloatValueByRange(pVert2->usZ, pTerrain->GetMaxZ());
            // Convert vertex
            if (bProcessLayer)
            {
                // Get object ID
                SObjFindInfo *findInfo = pTerrain->GetObjFindInfo(nVertexPos);
                int nObjectID = pnObjectIDs[findInfo->positions[0]];
                for (int nPos = 1; nPos < findInfo->nPosNum; nPos++)
                {
                    int nNewObjectID = pnObjectIDs[findInfo->positions[nPos]];
                    if (nNewObjectID == -1)
                        continue;
                    if (nObjectID == -1 || pTerrain->GetObject(nNewObjectID)->fpWindMultiplier <
                                               pTerrain->GetObject(nObjectID)->fpWindMultiplier)
                        nObjectID = nNewObjectID;
                }
                // Check for object existance for this vertex
                if (nObjectID != -1)
                {
                    if (pTerrain->GetObject(nObjectID)->eType == TOT_GRASS)
                    {
                        CPlot3D *pPlotBelow = mesh.GetData() + nVertexPos;
                        pPlot->x = pPlotBelow->x;
                        pPlot->y = pPlotBelow->y;
                    }
                    else
                    {
                        pPlot->x = fpIOff;
                        pPlot->y = fpYOff;
                    }
                }
                else
                {
                    pPlot->x = fpIOff;
                    pPlot->y = fpYOff;
                    pPlot->z = pTerrain->GetMinZ();
                }
            }
            else
            {
                pPlot->x = GetCoord(pVert2->sbXOff, fpIOff);
                pPlot->y = GetCoord(pVert2->sbYOff, fpYOff);
            }
            fpIOff += FP_CL_MP_SIZE;
            pPlot++;
            pVert2++;
            nVertexPos++;
        }
        fpYOff += FP_CL_MP_SIZE;
    }
    // Read layer geometry
    if (bLayerReadReq)
    {
        pSector += sizeof(SSectVert2) * N_V_PSECTOR;
        bLayerReadReq = FALSE;
        bProcessLayer = TRUE;
        goto ReadLayerGeometry;
    }
    // Set sector state
    AddState(ESS_GEOMETRY);
    return TRUE;
}

// ----------------------------------- Load D3D data
// ---------------------------------------------------------
void CSector::LoadD3D()
{
    assert(IsHaveState(ESS_GEOMETRY));
    LPBYTE pSector = pResourceData;

    // Create lvertexes
    if (bHaveLayers)
        lVertexes.SetSize(N_V_PSECTOR * 2);
    else
        lVertexes.SetSize(N_V_PSECTOR);

    fpMinZ = 1e30f;
    fpMaxZ = 0.0f;

    BOOL bLayerReadReq = bHaveLayers;
    SLVertex3D *pLVert = lVertexes.GetData();
    CPlot3D *pPlot = mesh.GetData();
    SSectVert2 *pVert2 = (SSectVert2 *)pSector;
    BOOL bProcessLayer = FALSE;
    int *pnObjectIDs = nObjectIDs.GetData();

ReadLayerLVertexes:
    // Загрузка LVertex-ов и вычесление для них нормалей
    int nVertexPos = 0;
    for (int j = 0; j < N_V_PSECTOR_S; j++)
    {
        for (int i = 0; i < N_V_PSECTOR_S; i++)
        {
            fpMinZ = Min(pPlot->z, fpMinZ);
            fpMaxZ = Max(pPlot->z, fpMaxZ);

            pLVert->cAlpha = 0xFF;
            pLVert->wObjectID = WORD(-1);
            // Convert vertex
            if (bProcessLayer)
            {
                // Get object ID
                SObjFindInfo *findInfo = pTerrain->GetObjFindInfo(nVertexPos);
                int nObjectID = pnObjectIDs[findInfo->positions[0]];
                for (int nPos = 1; nObjectID == -1 && nPos < findInfo->nPosNum; nPos++)
                    nObjectID = pnObjectIDs[findInfo->positions[nPos]];
                pLVert->wObjectID = WORD(nObjectID);
                if (nObjectID != -1)
                {
                    CTerrainObject *pTerrObj = pTerrain->GetObject(nObjectID);
                    pLVert->cAlpha = pTerrObj->cAlpha;
                }
                pLVert->baseVertex.x = pPlot->x;
                pLVert->baseVertex.y = pPlot->y;
                pLVert->baseVertex.z = pPlot->z;
                pLVert[-N_SECTOR_LAYER_OFFSET].fpDepth = pPlot->z - pPlot[-N_SECTOR_LAYER_OFFSET].z;
            }
            GetNormal(pVert2->uNormal, pLVert->vNorm.x, pLVert->vNorm.y, pLVert->vNorm.z);
            // advance pointers
            pLVert++;
            pPlot++;
            pVert2++;
            nVertexPos++;
        }
    }

    // Read layer geometry vertexes
    if (bLayerReadReq)
    {
        pSector += sizeof(SSectVert2) * N_V_PSECTOR;
        bLayerReadReq = FALSE;
        bProcessLayer = TRUE;
        goto ReadLayerLVertexes;
    }

    // Calculating number of tiles in each material group and fill tile indexes array
    pSector += sizeof(SSectVert2) * N_V_PSECTOR;
    int nMatCount = (nTextures + N_NUMBER_OF_LONG_TEXTURES) * 2; // Количество материалов
    // Both base and layer materials use the map's full texture domain.
    // Large maps can exceed 256 entries; fixed rows alias the next subpart
    // and finally read/write the stack as tile counts and allocation sizes.
    std::vector<int> matCounts[4];
    for (auto& counts : matCounts)
        counts.resize(nMatCount);

    int nAnimCount = 0;

    tilesCounts.SetSize(TERRTYPE_LAST);
    MemSetInt(tilesCounts.GetData(), 0, TERRTYPE_LAST);

    nTileIndexes.SetSize(bHaveLayerTiles ? N_TILES_PSECTOR * 2 : N_TILES_PSECTOR);
    int *pTileInd = nTileIndexes.GetData();
    TILE_ID *pTId = (TILE_ID *)pSector;

    BYTE *pTileRot = m_aTileRotation;
    for (int j = 0; j < N_TILES_PSECTOR_S; j++)
        for (int i = 0; i < N_TILES_PSECTOR_S; i++)
        {
            *pTileRot++ = GetTileRot(*pTId);
            int nTileInd = GetTileInd(*pTId++);
            int nMatInd = GetMatInd(nTileInd);
            int nSubPart = 2 * ((2 * j) / N_TILES_PSECTOR_S) + (2 * i) / N_TILES_PSECTOR_S;
            *pTileInd++ = nTileInd;
            if (pTerrain->GetTileAnimationPhases(nTileInd))
                nAnimCount++;
            matCounts[nSubPart][nMatInd]++;
            tilesCounts[pTerrain->GetTerrainType(nTileInd)]++;
        }
    //	Same for optional second layer
    if (bHaveLayerTiles)
    {
        int *pObjID = nObjectIDs.GetData();
        for (int j = 0; j < N_TILES_PSECTOR_S; j++)
            for (int i = 0; i < N_TILES_PSECTOR_S; i++)
            {
                if (*pObjID++ != -1)
                {
                    assert(*pTId != TILE_UNDEF);
                    int nTileInd = GetTileInd(*pTId);
                    int nMatInd = GetMatInd(nTileInd) + (nTextures + N_NUMBER_OF_LONG_TEXTURES);
                    int nSubPart = 2 * ((2 * j) / N_TILES_PSECTOR_S) + (2 * i) / N_TILES_PSECTOR_S;
                    *pTileInd = nTileInd;
                    if (pTerrain->GetTileAnimationPhases(nTileInd))
                        nAnimCount++;
                    matCounts[nSubPart][nMatInd]++;
                    tilesCounts[pTerrain->GetTerrainType(nTileInd)]++;
                }
                else
                {
                    // The render pass skips layer tiles without an object, even if a tile ID remains.
                    *pTileInd = -1;
                }
                pTileInd++;
                pTId++;
            }
    }

    // Setting sizes of arrays
    for (int j = 0; j < 4; j++)
    {
        tilesMasks[j].SetSize(nMatCount);
        txVertexes[j].SetSize(nMatCount);
        for (int i = 0; i < nMatCount; i++)
        {
            tilesMasks[j][i].SetSize(matCounts[j][i]);
            txVertexes[j][i].SetSize(matCounts[j][i] * N_VERT_PTILE);
        }
    }

    tilesAnimation.SetSize(nAnimCount);
    rendererPhaseRevision=NextTerrainPhaseRevision();
    if (bHaveLayerTiles)
        bHaveLayerTiles = TRUE;

    // Creating faces by materials groups
    // Reuse the same material domain as the sizing pass.
    for (auto& counts : matCounts)
        std::fill(counts.begin(), counts.end(), 0);

    pTId = (TILE_ID *)pSector;
    BOOL bLayerTilesReq = bHaveLayerTiles;
    int nGeomIndexAdd = 0;
    int nMatOffset = 0;
    nAnimCount = 0;
    bProcessLayer = FALSE;
CreateLayerTiles:
    for (int j = 0; j < N_TILES_PSECTOR_S; j++)
    {
        for (int i = 0; i < N_TILES_PSECTOR_S; i++)
        {
            // Get pointer to terrain object and alpha value of tile vertexes
            CTerrainObject *pTerrObj;
            if (bProcessLayer)
            {
                int nObjIndex = *pnObjectIDs++;
                if (nObjIndex == -1)
                {
                    pTId++;
                    continue;
                }
                pTerrObj = pTerrain->GetObject(nObjIndex);
            }
            if (*pTId == TILE_UNDEF)
            {
                pTId++;
                continue;
            }
            int nGeomVIndex = j * ((N_V_PSECTOR_S)*N_CL_PER_TILE_S) + i * N_CL_PER_TILE_S +
                              nGeomIndexAdd;

            // Check is tile present
            // Get UV info for this tile
            int nTileInd = GetTileInd(*pTId);
            int nMatInd = GetMatInd(nTileInd) + nMatOffset;
            int nSubPart = 2 * ((2 * j) / N_TILES_PSECTOR_S) + (2 * i) / N_TILES_PSECTOR_S;

            int nTileRot = GetTileRot(*pTId);
            int nTilePos = GetTilePos(nTileInd);
            SUVInfo *pUVInfo = pTerrain->GetUVInfo(nTileRot, nTilePos, nMatInd);
            pTId++;

            // Setup texture, pointers to geometry vertexes and faces
            assert(N_CL_PER_TILE_S == 2);
            int nTIndex = matCounts[nSubPart][nMatInd];
            int nVPos = nTIndex * N_VERT_PTILE;
            int nFPos = nTIndex * N_FACES_PTILE * 3;

            STXVertex *pTXVert = &txVertexes[nSubPart][nMatInd][nVPos];
            SLVertex3D *plVertexes = &lVertexes[nGeomVIndex];

            // Setup animation info
            int nAnimPhases = pTerrain->GetTileAnimationPhases(nTileInd);
            if (nAnimPhases)
            {
                SAnimatedTileInfo *pAInf = &tilesAnimation[nAnimCount++];
                pAInf->pTXVertexes = pTXVert;
                pAInf->nTileRot = nTileRot;
                pAInf->nTilePos = nTilePos;
                pAInf->nCurPhase = random.Get(nAnimPhases - 1);
                pAInf->nPhasesTotal = nAnimPhases;
                pAInf->nAnimProbability =
                    nRandomTileAnimsProbability[pTerrain->GetTerrainType(nTileInd)];
                pUVInfo = pTerrain->GetUVInfo(nTileRot, nTilePos + pAInf->nCurPhase);
            }

            // Fill TXVert
            int n = 0;
            for (int nj = 0; nj < 3; nj++)
            {
                for (int ni = 0; ni < 3; ni++)
                {
                    // Setting texture coordinates
                    pTXVert->fpU = pUVInfo->fpU[n];
                    pTXVert->fpV = 1.f - pUVInfo->fpV[n];

                    // Setting pointer to geometry vertex
                    SLVertex3D *pLVert = plVertexes + ni;
                    pTXVert->pLVert = pLVert;
                    pTXVert++;
                    n++;
                }
                plVertexes += N_V_PSECTOR_S;
            }

            // Setup masks
            BYTE *pMask = &tilesMasks[nSubPart][nMatInd][nTIndex];
            if (j == 0)
                *pMask = CSector::ETF_UP;
            else if (j == N_TILES_PSECTOR_S - 1)
                *pMask = CSector::ETF_DOWN;
            else
                *pMask = 0;
            if (i == 0)
                *pMask |= CSector::ETF_LEFT;
            else if (i == N_TILES_PSECTOR_S - 1)
                *pMask |= CSector::ETF_RIGHT;

            // Tile created
            matCounts[nSubPart][nMatInd]++;
        }
    }
    // Read layer tiles
    if (bLayerTilesReq)
    {
        bLayerTilesReq = FALSE;
        nGeomIndexAdd = N_V_PSECTOR;
        nMatOffset = nTextures + N_NUMBER_OF_LONG_TEXTURES;
        pnObjectIDs = nObjectIDs.GetData();
        bProcessLayer = TRUE;
        goto CreateLayerTiles;
    }
    // Create bounding volumes
    float fpSectorSize = float(N_CL_PSECTOR_S) * FP_CL_MP_SIZE;
    float fpXOff = float(nMapX) * fpSectorSize;
    float fpYOff = float(nMapY) * fpSectorSize;
    float fpHalfSectorSize = fpSectorSize / 2.f;
    fpMaxZ += FP_CL_MP_SIZE;
    fpMinZ -= FP_CL_MP_SIZE; // Add margin for waves
    float fpCenterZ = (fpMaxZ - fpMinZ) / 2.f + fpMinZ;
    boundVolume.SetCenter(CPlot3D(fpXOff + fpHalfSectorSize, fpYOff + fpHalfSectorSize, fpCenterZ));
    boundVolume.SetBox(CPlot3D(-fpHalfSectorSize, -fpHalfSectorSize, fpMinZ - fpCenterZ),
                       CPlot3D(fpHalfSectorSize, fpHalfSectorSize, fpMaxZ - fpCenterZ));

    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++)
        {
            int s = j * 2 + i;
            subPartBVs[s].SetCenter(
                CPlot3D(fpXOff + fpHalfSectorSize * 0.5f + float(i) * fpHalfSectorSize,
                        fpYOff + fpHalfSectorSize * 0.5f + float(j) * fpHalfSectorSize, fpCenterZ));
            subPartBVs[s].SetBox(CPlot3D(-fpHalfSectorSize * 0.5f, -fpHalfSectorSize * 0.5f,
                                         fpMinZ - fpCenterZ),
                                 CPlot3D(fpHalfSectorSize * 0.5f, fpHalfSectorSize * 0.5f,
                                         fpMaxZ - fpCenterZ));
        }

    AddState(ESS_D3D);

    // Calculate ObjID entered in this sector
    if (bHaveLayers)
    {
        SLVertex3D *pVert = lVertexes.GetData() + N_SECTOR_LAYER_OFFSET;
        for (int j = 0; j < N_V_PSECTOR_S * N_V_PSECTOR_S; j++, pVert++)
        {
            int nObjID = int(pVert->wObjectID);
            if (nObjID != int(WORD(-1)))
            {
                int i;
                for (i = 0; i < m_aPresentObj.GetSize(); i++)
                    if (m_aPresentObj[i] == nObjID)
                        break;
                if (i == m_aPresentObj.GetSize())
                    m_aPresentObj.Add(nObjID);
            }
        }
    }
    // set shifts
    if (bHaveLayers)
    {
        SSectorShiftInfo
            &aSectorShiftInfo = pTerrain->m_aSectorShifts[nMapY * pTerrain->GetXSectors() + nMapX];

        for (int i = 0; i < m_aPresentObj.GetSize(); i++)
        {
            CTerrainObject *pObj = pTerrain->GetObject(m_aPresentObj[i]);
            aSectorShiftInfo.aObjShift[m_aPresentObj[i]] = pObj->fGlobalShift;
        }
        ShiftLayers();
    }
}

/////////////////////////////////////////////////////////////////////////////////////
void CSector::ShiftLayers()
{
    ASSERT(bHaveLayers);
    SSectorShiftInfo
        &aSectorShiftInfo = pTerrain->m_aSectorShifts[nMapY * pTerrain->GetXSectors() + nMapX];
    for (;;)
    {
        int i = 0;
        for (; i < m_aPresentObj.GetSize(); i++)
            if (aSectorShiftInfo.aObjShift[m_aPresentObj[i]] != 0)
                break;
        if (i == m_aPresentObj.GetSize())
            break;
        SLVertex3D *pVert = lVertexes.GetData() + N_SECTOR_LAYER_OFFSET;
        CPlot3D *pPt = mesh.GetData() + N_SECTOR_LAYER_OFFSET;
        int nShiftObjID = m_aPresentObj[i];
        float fpShift = aSectorShiftInfo.aObjShift[m_aPresentObj[i]];
        for (int j = 0; j < N_V_PSECTOR_S * N_V_PSECTOR_S; j++, pVert++, pPt++)
        {
            int nObjID = int(pVert->wObjectID);
            if (nObjID == nShiftObjID) //!= int(WORD(-1)) )
            {
                pVert->baseVertex.z += fpShift; // aSectorShiftInfo.aObjShift[nObjID];
                pPt->z += fpShift;
            }
        }
        aSectorShiftInfo.aObjShift[m_aPresentObj[i]] = 0;
    }
}

/////////////////////////////////////////////////////////////////////////////////////
void CSector::Free()
{
    lVertexes.SetSize(0);
    for (int j = 0; j < 4; j++)
    {
        for (int i = 0; i < tilesMasks[j].GetSize(); i++)
            tilesMasks[j][i].SetSize(0);
        for (int i = 0; i < txVertexes[j].GetSize(); i++)
            txVertexes[j][i].SetSize(0);
    }
    Clear();
}

/////////////////////////////////////////////////////////////////////////////////////
void CSector::Clear()
{
    nMapX = -1;
    nMapY = -1;
    nLOD = 0;
    bLUHigher = bRDHigher = FALSE;
    bHaveLayers = FALSE;
    bHaveLayerTiles = FALSE;
    pResourceData = NULL;
    pTerrain = NULL;
    nTextures = -1;
    nTilesPerTex = -1;
    state = ESS_NO;
    nMngAccessTime = 0;
    nClipFlag = TRV_INVISIBLE;
    m_isModifid = false;
    m_fShiftHieght = 0.0f;
    rendererPhaseRevision=NextTerrainPhaseRevision();
}

/////////////////////////////////////////////////////////////////////////////////////

BOOL CSector::SetState(ESectorState st, CTerrain *pTerrain)
{
    if (IsHaveState(st))
        return TRUE;
    if (st >= ESS_D3D && !IsHaveState(ESS_D3D))
        LoadD3D();
    if (st >= ESS_SHOWN)
        AddState(ESS_SHOWN);
    return IsHaveState(st);
}

/////////////////////////////////////////////////////////////////////////////////////
void CSector::Segment(CTerrain *pTerrain, int nSegmentNumber)
{
    if (OwnedRender::E2TerrainAnimationOwned() &&
        OwnedRender::E2AdvanceTerrainTiles(tilesAnimation.GetData(), tilesAnimation.GetSize(),
            nSegmentNumber, pTerrain->IsHaveRenderState(CTerrain::ETRS_ANIMATED_TILES) != 0,
            [] { return random.Get(1, 1000); },
            [this] { rendererPhaseRevision = NextTerrainPhaseRevision(); }))
    {
        rendererUvsDeferred = true;
        return;
    }
    if (rendererUvsDeferred)
    {
        // Returning to the stock consumer must restore every current UV,
        // including a non-animation tick. This does not advance phases/RNG.
        for (int i = 0; i < tilesAnimation.GetSize(); ++i)
        {
            SAnimatedTileInfo &tile = tilesAnimation[i];
            SUVInfo *uv = pTerrain->GetUVInfo(tile.nTileRot, tile.nTilePos + tile.nCurPhase);
            for (int j = 0; j < 9; ++j)
            {
                tile.pTXVertexes[j].fpU = uv->fpU[j];
                tile.pTXVertexes[j].fpV = 1.f - uv->fpV[j];
            }
        }
        rendererUvsDeferred = false;
    }
    /////////////////////////////
    // Processing animated tiles
    /////////////////////////////
    if (nSegmentNumber % 3 == 0 && pTerrain->IsHaveRenderState(CTerrain::ETRS_ANIMATED_TILES))
    {
        SAnimatedTileInfo *pAInf = tilesAnimation.GetData();
        for (int i = 0; i < tilesAnimation.GetSize(); i++, pAInf++)
        {
            if (pAInf->nCurPhase == 0)
                if (pAInf->nAnimProbability < 1000)
                    if (random.Get(1, 1000) > static_cast<unsigned int>(pAInf->nAnimProbability))
                        continue;
            pAInf->nCurPhase = (pAInf->nCurPhase + 1) % pAInf->nPhasesTotal;
            rendererPhaseRevision=NextTerrainPhaseRevision();
            SUVInfo *pUVInfo = pTerrain->GetUVInfo(pAInf->nTileRot,
                                                   pAInf->nTilePos + pAInf->nCurPhase);
            STXVertex *pTXVert = pAInf->pTXVertexes;
            for (int j = 0; j < 9; j++)
            {
                pTXVert->fpU = pUVInfo->fpU[j];
                pTXVert->fpV = 1.f - pUVInfo->fpV[j];
                pTXVert++;
            }
        }
    }
    ///////////////////////////////
    // Processing waves
    ///////////////////////////////
    if (!bHaveLayers || !pTerrain->IsHaveRenderState(CTerrain::ETRS_WAVES))
        return;
    // Get wind info
    CPlot3D windDirection;
    float windForce, windPhase;
    pTerrain->GetWindInfo(&windDirection, &windForce, &windPhase);
    float fpAddSinX = windDirection.x * FP_CL_MP_SIZE, fpAddSinY = windDirection.y * FP_CL_MP_SIZE;
    // Get pointer to layer vertexes
    CPlot3D *pPlot = mesh.GetData() + N_SECTOR_LAYER_OFFSET;
    SLVertex3D *pVert = lVertexes.GetData() + N_SECTOR_LAYER_OFFSET;
    // Get pointer to noise
    const float *pNoise = pTerrain->GetWindNoiseInfo();
    // Get initial value for single
    float fpSineValY = pPlot->x * windDirection.x + pPlot->y * windDirection.y;
    fpSineValY = float(fmod(fpSineValY + 2 * FP_PI, 2 * FP_PI));
    // Set initial object ID
    int nObjectID = -1;
    ETERR_OBJ_TYPE eObjectType = TOT_UNDEF;
    float fpStartObjectPhase = 0.0f;
    float fpObjectWindForce = 0.0f;
    float fpWarpSpeed = 0.0f;
    // Loop trough all layer vertexes
    for (int j = 0; j < N_V_PSECTOR_S; j++)
    {
        float fpSineVal = fpSineValY;
        for (int i = 0; i < N_V_PSECTOR_S; i++)
        {
            int nObjID = int(pVert->wObjectID);
            if (nObjID != int(WORD(-1)))
            {
                if (nObjID != nObjectID)
                {
                    // Get terrain object for this vertex
                    nObjectID = nObjID;
                    CTerrainObject *pObject = pTerrain->GetObject(nObjectID);
                    eObjectType = pObject->eType;
                    fpObjectWindForce = windForce * pObject->fpWindMultiplier;
                    // CRAP
                    fpWarpSpeed = 0.05f; // pObject->fpWarpSpeed * 0.01f;
                    float fpNewPhase = windPhase * pObject->fpWindMultiplier;
                    fpNewPhase = float(fmod(fpNewPhase, 2 * FP_PI));
                    float fpDPhase = fpNewPhase - fpStartObjectPhase;
                    fpStartObjectPhase = fpNewPhase;
                    fpSineValY += fpDPhase;
                    fpSineVal += fpDPhase;
                }
                float fpSinAlpha = fpSineVal + *pNoise;
                float fpSine = pTerrain->FastSine(fpSinAlpha);
                // That should be used on unregular network
                // float fpSin = float( sin( pVert->fpX * windDirection.x
                //	+ pVert->fpY * windDirection.y + windPhase + *pNoise ) );
                float fpWaveValue = fpSine * fpObjectWindForce;
                if (eObjectType == TOT_GRASS)
                {
                    // Do not set wave to grass borders
                    if (IsNegative(pVert->fpDepth))
                    {
                        // Set X & Y of the vertex according the wave value
                        pPlot->x = fpWaveValue + pVert->baseVertex.x;
                        pPlot->y = fpWaveValue + pVert->baseVertex.y;
                    }
                }
                else
                {
                    // Set Z of the vertex according the wave value
                    pPlot->z = fpWaveValue * 0.25f + pVert->baseVertex.z;
                    fpSinAlpha = theWorld.GetPreciseTime() *
                                 fpWarpSpeed; //( i + j ) * 3.14159f;// +
                    pPlot->x = pTerrain->FastSine(i * 3.1415926f / 4 + fpSinAlpha) *
                                   fpObjectWindForce * 3 +
                               pVert->baseVertex.x;
                    pPlot->y = pTerrain->FastSine(j * 3.1415926f / 4 + fpSinAlpha) *
                                   fpObjectWindForce * 3 +
                               pVert->baseVertex.y;
                }
            }
            pVert++;
            pPlot++;
            pNoise++;
            fpSineVal += fpAddSinX;
        }
        fpSineValY += fpAddSinY;
    }
}

//-------------------------------------------------------------------------------------------------------
void CSector::Save(LPBYTE pData)
{
    pData += sizeof(SSectorHeader);
    for (int i = 0; i < N_V_PSECTOR_S * N_V_PSECTOR_S; i++, pData += sizeof(SSectVert2))
        GetSaveVertex(i, (SSectVert2 *)pData);

    if (bHaveLayers)
        pData += sizeof(SSectVert2) * N_V_PSECTOR_S * N_V_PSECTOR_S;

    TILE_ID *pTID = (TILE_ID *)pData;
    for (int i = 0; i < N_TILES_PSECTOR; i++, pTID++)
        *pTID = FormTileID(m_aTileRotation[i], nTileIndexes[i]);

    m_isModifid = false;
}

void CSector::CopyRendererState(EIRenderTerrainSectorV5& row,std::vector<uint32_t>& phases) const
{
    row.lod=nLOD;row.subparts=0;row.stitch=(bLUHigher?1u:0u)|(bRDHigher?2u:0u);
    if(nClipFlag!=TRV_INVISIBLE)for(unsigned i=0;i<4;++i)
        if(subPartClipFlags[i]!=TRV_INVISIBLE)row.subparts|=1u<<i;
    if(row.phase_revision!=rendererPhaseRevision || phases.size()!=tilesAnimation.GetSize()){
        phases.resize(tilesAnimation.GetSize());
        for(size_t i=0;i<phases.size();++i)phases[i]=tilesAnimation[int(i)].nCurPhase;
    }
    row.phase_revision=rendererPhaseRevision;row.phases=phases.data();row.phase_count=uint32_t(phases.size());
}
void CSector::CopyRendererSector(void* destination)
{
    LPBYTE bytes=static_cast<LPBYTE>(destination)+sizeof(SSectorHeader);
    if(IsHaveState(ESS_D3D))for(int i=0;i<N_V_PSECTOR;++i)
        GetSaveVertex(i,reinterpret_cast<SSectVert2*>(bytes+i*sizeof(SSectVert2)));
    bytes+=sizeof(SSectVert2)*N_V_PSECTOR*(bHaveLayers?2:1);
    TILE_ID* tiles=reinterpret_cast<TILE_ID*>(bytes);
    for(int i=0;i<N_TILES_PSECTOR;++i)tiles[i]=FormTileID(m_aTileRotation[i],nTileIndexes[i]);
    // Deliberately does not call Save: source modified/save state is preserved.
}

void CSector::GetSaveVertex(int nNum, SSectVert2 *pVertexToSave)
{
    CPlot3D *pVertex = &mesh[nNum];
    SLVertex3D *pLVertex = &lVertexes[nNum];

    // Converte normal
    pVertexToSave->uNormal = GetNormal(pLVertex->vNorm.x, pLVertex->vNorm.y, pLVertex->vNorm.z);

    // Converte z offset
    pVertexToSave->usZ = GetUShortValueByRange(pVertex->z, pTerrain->GetMaxZ());

    // Converte x,y offset
    float fCX = float((nMapX * (N_V_PSECTOR_S - 1)) + nNum % N_V_PSECTOR_S) * FP_CL_MP_SIZE;
    float fCY = float((nMapY * (N_V_PSECTOR_S - 1)) + nNum / N_V_PSECTOR_S) * FP_CL_MP_SIZE;
    pVertexToSave->sbXOff = GetOffset(pVertex->x, fCX);
    pVertexToSave->sbYOff = GetOffset(pVertex->y, fCY);
}

//-------------------------------------------------------------------------------------------------------
void CSector::SetTile(int nX, int nY, int nRot, int nTile)
{
    nTileIndexes[nY * N_TILES_PSECTOR_S + nX] = nTile;
    m_aTileRotation[nY * N_TILES_PSECTOR_S + nX] = nRot;
    pTerrain->ChangeRendererRevision();
    m_isModifid = true;
}

void CSector::GetTile(int nX, int nY, int *nRot, int *nTile)
{
    *nTile = nTileIndexes[nY * N_TILES_PSECTOR_S + nX];
    *nRot = m_aTileRotation[nY * N_TILES_PSECTOR_S + nX];
}
