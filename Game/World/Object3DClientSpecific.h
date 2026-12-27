#pragma once
#include <cstdint>
#include <memory>
#include "../OwnedRender/ModelPreviewVisualRole.h"
namespace owned { struct ModelPreviewViews; struct VisualAssemblyAsset; struct VisualClipVisibility; struct VisualClipSelection; }

#include "riding_idle.h"
#include "Object.h"
#include "../Graphics/Material.h"
#include "../Graphics/Texture.h"

/////////////////////////////////////////////////////////////////////////////////////
const DWORD OCS_RESHADOW = MAKE_FLAG(CGB_LAST_BIT, 0);

const DWORD OCS_LAST_BIT = MAKE_LAST_BIT(CGB_LAST_BIT, 0);
/////////////////////////////////////////////////////////////////////////////////////
// struct SMaterialFigureSet
// contain figure <=> material respection information (one material with several figures)
struct SMaterialFigureSet
{
public:
    CMaterial *lpMaterial;
    CSimplyArray<CFigure *, CFigure *&> figures;

public:
    SMaterialFigureSet();
    ~SMaterialFigureSet();

    BOOL IsEmpty() const { return (figures.GetSize() == 0); }

    BOOL AddFigure(CFigure *lpFigure);
    BOOL RemoveFigure(CFigure *lpFigure);
    BOOL RemoveAll();
};
/////////////////////////////////////////////////////////////////////////////////////
// struct STextureMaterialSet
// contain texture <=> SMaterialFigureSet respection information (one texture with several
// SMaterialFigureSet)
struct STextureMaterialSet
{
public:
    CTexture *lpTexture;
    CSimplyArray<SMaterialFigureSet *, SMaterialFigureSet *&> matgroups;

public:
    STextureMaterialSet();
    ~STextureMaterialSet();

    BOOL IsEmpty() const;

    BOOL AddMaterial(CMaterial *lpMaterial);
    BOOL AddFigure(CFigure *lpFigure, int nMaterialTypeID);
    BOOL RemoveFigure(CFigure *lpFigure);
    void RemoveAll();
};
/////////////////////////////////////////////////////////////////////////////////////
class CObject3DClientSpecific : public CObject3DSpecific
{
private:
    STextureMaterialSet
        *sets[2]; // object's figures, sorted by texture/material (primary and secondary sets)
    //
    CSimplyArray<CTexture *, CTexture *&> textures;    // textures of this objects
    CSimplyArray<CMaterial *, CMaterial *&> materials; // materials of this objects
    int pos;                                           // for textures/materials iteration only
    // shadow rendering information
    CXYZW4Array shadowvertices;         // geometry vertices for shadow rendering
    CPlot2DArray shadowmaps;            // shadow maps
    CWORDArray shadowindices;           // indices for shadow rendering
    ITexturePtr pShadowTexture;         // shadow rendering texture
    DWORD modShadowLastBuild = 0;
    CTRect<float> shadowrect;           // shadow rect
    mutable SBoundingVolume bvShadowBV; // shadow bounding volume (from last build)
    //
    CRect rcRect; // screen bounding rect
    ITexturePtr pWoundsTexture;
    CString szPrimaryTextureName;   // primary texture name (for further loading)
    CString szSecondaryTextureName; // secondary texture name (for further loading)
    //
    std::vector<CRect> nativePickParts;
    float fpTime;
    DWORD dwLastLightTime; // time, then this object was relighted (in milliseconds)
    struct NeutralPose {
        std::weak_ptr<const char> lease;
        std::uint64_t placement = 0, source = 0;
        DWORD flags = 0;
        SComplection shape{};
    } neutralPose;
    std::shared_ptr<const owned::environment::Asset> nativePose;
    owned::gltf::RidingIdleState nativeRidingIdle;
    CPlot3D previousStridePosition;
    float stridePhase = 0;
    bool trackingStride = false;
    bool ownedAppearanceAttempted = false;
    std::uint64_t ownedAppearanceRevision = 0;
    //
    float fScaleX, fScaleY, fScaleZ;

private:

    OwnedRender::ModelPreviewVisualRole ownedPreviewVisualRole;
    std::shared_ptr<owned::ModelPreviewViews> ownedPreviewViews;
    std::shared_ptr<const owned::VisualAssemblyAsset> ownedPreviewAssembly;
    std::uint64_t ownedPreviewSerial = 0, ownedPreviewResource = 0, ownedPreviewRevision = 0;
    std::shared_ptr<const owned::VisualAssemblyAsset> BuildOwnedAssembly(
        std::uint64_t& revision, const char** failedStage) noexcept;
    BOOL DrawModelPreview(CRenderer* renderer);
    bool PrepareOwnedResources(bool publishAppearance = true);
    bool PublishOwnedAppearance() noexcept;
    bool PublishOwnedPose() noexcept;

public:
    bool PrepareOwnedVisual(CRenderer *pRend, bool visibleOnScreen);
    CObject3DClientSpecific();
    virtual ~CObject3DClientSpecific();
    // create/destroy
    virtual BOOL Create();
    virtual void Destroy();
    //
    LPTEXTURE GetShadowTexture() { return pShadowTexture; }
    //
    void SetLastLightTime(DWORD dwNewTime) { dwLastLightTime = dwNewTime; }
    DWORD GetLastLightTime() const { return dwLastLightTime; }
    //
    void SetScale(float fSX, float fSY, float fSZ)
    {
        fScaleX = fSX;
        fScaleY = fSY;
        fScaleZ = fSZ;
    }
    void InvalidateOwnedAppearance() noexcept;
    void SetOwnedPreviewVisualRole(bool mainHero);
    virtual void GetScaleCoeffs(float &fSX, float &fSY, float &fSZ) const
    {
        fSX = fScaleX;
        fSY = fScaleY;
        fSZ = fScaleZ;
    }
    bool GetScaleMatrix(SHMatrix &matrix) const;
    // figures-in-object management
    virtual BOOL AddFigure(CFigure *lpFigure);
    virtual BOOL RemoveFigure(CFigure *lpFigure);
    virtual CFigure *RemoveFigure(LPCSTR pszFigureName);
    virtual CFigure *FindFigure(int nFigureTypeID);
    virtual CFigure *FindFigure(LPCSTR pszFigureName);
    // test for selection
    virtual BOOL CanSelectRoughly(const CPoint &point) const;
    virtual BOOL IsCanSelect(const CPoint &point);
    virtual BOOL IsCanSelect(const CRect &rect);
    //
    void RecalcScreenRect();
    // texture/material-in-object
    CTexture *AddNewTexture(ETypeIDs tidTextureTypeID);
    CTexture *FindTexture(ETypeIDs tidTextureTypeID);
    CTexture *ChangeTexture(CTexture *lpNewTexture);
    BOOL RebindSecondaryTexture(LPCSTR name, BOOL bReportMissing = TRUE);
    BOOL RebindPrimaryTexture(LPCSTR name, BOOL bReportMissing = TRUE);
    BOOL EnsurePrivatePrimaryAtlas(DWORD unitID);
    CMaterial *AddNewMaterial(ETypeIDs tidTextureTypeID, ETypeIDs tidMaterialTypeID);
    CMaterial *FindMaterial(ETypeIDs tidTextureTypeID, ETypeIDs tidMaterialTypeID);
    //
    const CString &GetPrimaryTextureName() const { return szPrimaryTextureName; }
    const CString &GetSecondaryTextureName() const { return szSecondaryTextureName; }
    //
    BOOL ReplacePrimaryTexture(LPCSTR name);
    BOOL LoadTextures(LPCSTR pszPrimaryTextureName, LPCSTR pszSecondaryTextureName,
                      BOOL bReportMissing = TRUE);
    void SetMaterials();
    void StepInvisibility(float fpTime);
    void SetAsVisible();
    void StepStun(float fpTime);
    void SetUnstun();
    // wounds
    BOOL LoadWounds(LPCSTR pszWoundsTextureName, const CBYTEArray *expectedData = nullptr);
    void ReleaseWounds();
    const CTexture *GetWoundsTexture() const { return pWoundsTexture; }
    // texture/material iterating
    CMaterial *GetFirstMaterial();
    CMaterial *GetNextMaterial();
    CTexture *GetFirstTexture();
    CTexture *GetNextTexture();
    CTexture *GetPrimaryTexture();
    CTexture *GetSecondaryTexture();
    // selection
    virtual void Select(BOOL bSelect);
    virtual void Preselect(BOOL bSelect);
    // highlight function
    void Highlight(BOOL bHighlight);
    // drawing
    virtual BOOL Draw(CRenderer *pRend, CRect *pRect);
private:
    BOOL DrawModelParts(CRenderer *pRend, CRect *pRect);
public:

    // shadow functions
    bool IsNeedShadow() const;       // is this object cast shadow in current settings ?
    bool IsNeedRecalcShadow() const; // is this object require shadow recalculation in this frame ?
    void RemoveShadowInformation();
    //
    virtual void FinalDataLoading();
    // class identification functions
    virtual LPCSTR GetGameClassName() const { return "CObject3DClientSpecific"; };
    virtual EClassIDs WhoAmI() const { return HPC_OBJECT3DCLIENTSPECIFIC; };
};
/////////////////////////////////////////////////////////////////////////////////////
inline bool CObject3DClientSpecific::GetScaleMatrix(SHMatrix &matrix) const
{
    if ((fScaleX == 1) && (fScaleY == 1) && (fScaleZ == 1))
        return false;
    Zero(matrix);
    matrix._11 = fScaleX;
    matrix._22 = fScaleY;
    matrix._33 = fScaleZ;
    matrix._44 = 1.0f;
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// creates shadow shift=scale matrix from current min/max values
inline CTexture *CObject3DClientSpecific::GetPrimaryTexture()
{
    if (sets[0])
        return sets[0]->lpTexture;
    else
        return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
inline CTexture *CObject3DClientSpecific::GetSecondaryTexture()
{
    if (sets[1])
        return sets[1]->lpTexture;
    else
        return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
