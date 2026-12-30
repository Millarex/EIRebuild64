// These methods run on the source render owner. Readback never loads a sector,
// advances tile animation, clears modified flags or changes simulation state.
HRESULT CTerrain::CopyRendererMember(const char* name,void* destination,uint32_t capacity,uint32_t* size)
{
    if(!size||!name)return E_INVALIDARG;*size=0;
    DWORD bytes=0;auto* data=mapRes.GetFile(name,&bytes);
    if(!data)return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    *size=bytes;
    const HRESULT hr=!destination?S_OK:capacity<bytes?HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER):S_OK;
    if(destination&&SUCCEEDED(hr)){
        memcpy(destination,data,bytes);
        POSITION pos=sectorLRU.GetHeadPosition();
        while(pos){CSector* sector=sectorLRU.GetNext(pos);char sectorName[256];
            GetSectorName(sector->GetMapX(),sector->GetMapY(),const_cast<char*>((LPCSTR)szBaseName),sectorName);
            if(!strcmp(name,sectorName) && sector->IsHaveState(CSector::ESS_GEOMETRY) && sector->IsModifid()){
                sector->CopyRendererSector(destination);break;
            }
        }
    }
    mapRes.CloseFile(data);return hr;
}

HRESULT CTerrain::CopyRendererBaseVertices(uint32_t index,float* rows,uint32_t count)
{
    if(!rows||count!=1089*6||index>=uint32_t(GetSectorsNumber()))return E_INVALIDARG;
    POSITION pos=sectorLRU.GetHeadPosition();
    while(pos){CSector* sector=sectorLRU.GetNext(pos);
        if(uint32_t(sector->GetMapY()*nXSectors+sector->GetMapX())!=index)continue;
        if(!sector->IsHaveState(CSector::ESS_D3D))return S_FALSE;
        const CPlot3D* vertices=sector->GetMeshPtr();const SLVertex3D* normals=sector->GetLVertexPtr();
        for(unsigned v=0;v<1089;++v){rows[v*6]=vertices[v].x;rows[v*6+1]=vertices[v].y;rows[v*6+2]=vertices[v].z;
            rows[v*6+3]=normals[v].vNorm.x;rows[v*6+4]=normals[v].vNorm.y;rows[v*6+5]=normals[v].vNorm.z;}
        return S_OK;
    }
    return S_FALSE;
}

void CTerrain::ReleaseOwnedTerrain(CRenderer* renderer)
{
    OwnedRender::E1RetireTerrain(this);
    if(renderer && renderer->GetD3D())renderer->GetD3D()->GetOwnedRenderer().ReleaseTerrain();
}

bool CTerrain::TryOwnedTerrain(CRenderer* renderer)
{
    owned::OwnedTerrainGeometryValues values;
    values.revision = rendererRevision; values.structural_revision = rendererRevision;
    values.noise_revision = rendererRevision;
    for (int i = 0; i < GetObjectsNumber(); ++i) {
        values.layer_shifts.push_back(GetObject(i)->fGlobalShift);
        values.animation.maximum_wind_multiplier = (std::max)(values.animation.maximum_wind_multiplier,
            std::abs(GetObject(i)->fpWindMultiplier));
    }
    if (fpNoises.GetSize() != values.wind_noise.size()) {
        OwnedRender::E1RetireTerrain(this);
        GameJournal::Count("RENDER", "terrain_frame_publication_failed", "wind_noise_size");
        return false;
    }
    std::copy_n(fpNoises.GetData(), values.wind_noise.size(), values.wind_noise.begin());
    auto& animation = values.animation;
    animation.wind_direction[0] = windDirection.x; animation.wind_direction[1] = windDirection.y;
    animation.wind_force = fpWindForce; animation.wind_force_normalized = fpWindForce01;
    animation.wind_phase = fpWindPhase; animation.precise_time = theWorld.GetPreciseTime();
    animation.waves_enabled = (renderState & ETRS_WAVES) != 0;
    animation.animated_tiles_enabled = (renderState & ETRS_ANIMATED_TILES) != 0;
    animation.tiles_per_texture_side = nTilesPerTexSide;
    animation.liquid_detail_time = animation.precise_time;
    if (renderState & ETRS_BORDER_FOG) {
        animation.fog_enabled = 1;
        animation.fog_distance = theSettings.fpTerrainBorderFogDistance;
        animation.fog_min[0] = animation.fog_min[1] = animation.fog_distance + FP_CL_MP_SIZE;
        animation.fog_max[0] = GetMaxX() - animation.fog_distance - FP_CL_MP_SIZE;
        animation.fog_max[1] = GetMaxY() - animation.fog_distance - FP_CL_MP_SIZE;
    }
    const auto& placement = GetPlacement();
    std::array<float,16> matrix;
    memcpy(matrix.data(), &placement, sizeof(placement));
    if (!OwnedRender::E1PublishTerrainFrame(this, values, matrix)) {
        GameJournal::Count("RENDER", "terrain_frame_publication_failed", "source_or_frame_unavailable");
    }
    std::vector<std::uint64_t> atlases;
    atlases.reserve(textures.GetSize());
    for (int i = 0; i < textures.GetSize(); ++i) {
        const auto* surface = textures[i] ? textures[i]->GetSurface() : nullptr;
        atlases.push_back(surface ? surface->OwnedSurfaceId() : 0);
    }
    OwnedRender::E1PublishTerrainAtlases(this, atlases);
    std::vector<OwnedRender::E1TerrainSectorValues> sectorValues;
    POSITION resident = sectorLRU.GetHeadPosition();
    while (resident) {
        CSector* sector = sectorLRU.GetNext(resident);
        if (!sector->IsHaveState(CSector::ESS_SHOWN)) continue;
        OwnedRender::E1TerrainSectorValues value;
        value.sector = uint32_t(sector->GetMapY()*nXSectors+sector->GetMapX());
        EIRenderTerrainSectorV5 row{};
        sector->CopyRendererState(row, value.phases);
        sectorValues.push_back(std::move(value));
    }
    if (!OwnedRender::E1PublishTerrainSectors(this, sectorValues))
        GameJournal::Count("RENDER", "terrain_sector_publication_failed", "source_or_phases_invalid");
    if (renderer && renderer->GetGPU()->IsHaveMatrix(MAT_STACK_PROJSPACE)) {
        owned::OwnedTerrainFrameInputs view;
        view.terrain_origin = {placement._14, placement._24, placement._34};
        view.camera_position = {theCamera.GetCP().x, theCamera.GetCP().y, theCamera.GetCP().z};
        view.lod_distances = {theSettings.fpTerrainLODs[0], theSettings.fpTerrainLODs[1]};
        view.maximum_lod = nMaxLOD;
        view.runtime_texture_count = nTextures;
        view.terrain_render_state = renderState;
        const auto& clip = renderer->GetGPU()->GetMatrix(MAT_STACK_PROJSPACE);
        memcpy(view.object_to_clip.data(), &clip, sizeof(clip));
        view.game_visibility_domain_present = true;
        view.game_visibility_min_y = nClipMinSectorY;
        for (int i = 0; i < viewableSectorsMinX.GetSize(); ++i)
            view.game_visibility_rows.push_back({viewableSectorsMinX[i], viewableSectorsMaxX[i]});
        if (!OwnedRender::E1PublishTerrainView(this, view))
            GameJournal::Count("RENDER", "terrain_view_publication_failed", "source_or_view_invalid");
    }
    return false; // Preparation only; colour is submitted after native shadows.
}
