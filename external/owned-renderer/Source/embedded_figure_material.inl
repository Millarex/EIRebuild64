HRESULT Renderer::compose_embedded_figure_texture(ID3D11ShaderResourceView* primary,
 ID3D11ShaderResourceView* secondary, ComPtr<ID3D11ShaderResourceView>& combined) {
 HRESULT hr=S_OK;
  ComPtr<ID3D11Device> owner; secondary->GetDevice(&owner);
  if(owner.Get()!=device_.Get())return E_INVALIDARG;
  // Combine the two authored layers before c56's ordinary material pipeline.
  // Overlay alpha changes RGB only; primary alpha still owns alpha testing.
  const auto& shader=kEmbeddedFigureLayerShader;
  if (embedded_figure_vs_) {
   ComPtr<ID3D11Device> shaderDevice; embedded_figure_vs_->GetDevice(&shaderDevice);
   if(shaderDevice.Get()!=device_.Get()) {
    embedded_figure_vs_.Reset(); embedded_figure_ps_.Reset(); embedded_figure_sampler_.Reset();
   }
  }
  if (!embedded_figure_vs_ || !embedded_figure_ps_) {
  ComPtr<ID3DBlob> bytecode, errors;
  hr=D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"vs","vs_5_0",0,0,&bytecode,&errors);
  if (FAILED(hr)) return hr;
  hr=device_->CreateVertexShader(bytecode->GetBufferPointer(),bytecode->GetBufferSize(),nullptr,&embedded_figure_vs_);
  if (FAILED(hr)) return hr;
  bytecode.Reset(); errors.Reset();
  hr=D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&bytecode,&errors);
  if (FAILED(hr)) return hr;
  hr=device_->CreatePixelShader(bytecode->GetBufferPointer(),bytecode->GetBufferSize(),nullptr,&embedded_figure_ps_);
  if (FAILED(hr)) return hr;
  }
  ComPtr<ID3D11Resource> resource; primary->GetResource(&resource);
  ComPtr<ID3D11Texture2D> source;
  hr=resource.As(&source); if (FAILED(hr)) return hr;
  D3D11_TEXTURE2D_DESC desc{}; source->GetDesc(&desc);
  desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM; desc.ArraySize=1;
  desc.MipLevels=0; desc.SampleDesc={1,0}; desc.Usage=D3D11_USAGE_DEFAULT;
  desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
  desc.CPUAccessFlags=0; desc.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
  ComPtr<ID3D11Texture2D> texture;
  hr=device_->CreateTexture2D(&desc,nullptr,&texture); if (FAILED(hr)) return hr;
  ComPtr<ID3D11RenderTargetView> target;
  hr=device_->CreateRenderTargetView(texture.Get(),nullptr,&target); if (FAILED(hr)) return hr;
  hr=device_->CreateShaderResourceView(texture.Get(),nullptr,&combined); if (FAILED(hr)) return hr;
  D3D11_SAMPLER_DESC sampling{}; sampling.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sampling.AddressU=sampling.AddressV=sampling.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
  sampling.MaxLOD=D3D11_FLOAT32_MAX;
  if(!embedded_figure_sampler_) {
   hr=device_->CreateSamplerState(&sampling,&embedded_figure_sampler_); if (FAILED(hr)) return hr;
  }
  std::array<ComPtr<ID3D11RenderTargetView>,D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> oldTargets;
  std::array<ID3D11RenderTargetView*,D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> rawTargets{};
  ComPtr<ID3D11DepthStencilView> oldDepth;
  context_->OMGetRenderTargets(UINT(rawTargets.size()),rawTargets.data(),&oldDepth);
  for(UINT i=0;i<rawTargets.size();++i)oldTargets[i].Attach(rawTargets[i]);
  ComPtr<ID3D11RasterizerState> oldRaster;
  ComPtr<ID3D11BlendState> oldBlend; FLOAT blendFactor[4]; UINT mask=0;
  ComPtr<ID3D11DepthStencilState> oldStencil; UINT reference=0;
  context_->RSGetState(&oldRaster);
  context_->OMGetBlendState(&oldBlend,blendFactor,&mask);
  context_->OMGetDepthStencilState(&oldStencil,&reference);
  std::array<D3D11_VIEWPORT,D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> oldViewports{};
  UINT count=UINT(oldViewports.size());
  context_->RSGetViewports(&count,oldViewports.data());
  D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
  context_->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
  context_->RSSetViewports(1,&viewport);
  context_->RSSetState(nullptr); context_->OMSetBlendState(nullptr,nullptr,0xffffffff);
  context_->OMSetDepthStencilState(nullptr,0);
  context_->IASetInputLayout(nullptr);
  context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context_->VSSetShader(embedded_figure_vs_.Get(),nullptr,0); context_->PSSetShader(embedded_figure_ps_.Get(),nullptr,0);
  context_->GSSetShader(nullptr,nullptr,0);
  ID3D11ShaderResourceView* inputs[]={primary,secondary};
  context_->PSSetShaderResources(0,2,inputs);
  context_->PSSetSamplers(0,1,embedded_figure_sampler_.GetAddressOf());
  context_->Draw(3,0);
  ID3D11ShaderResourceView* empty[]={nullptr,nullptr};
  context_->PSSetShaderResources(0,2,empty);
  context_->OMSetRenderTargets(UINT(rawTargets.size()),rawTargets.data(),oldDepth.Get());
  context_->RSSetViewports(count,oldViewports.data());
  context_->RSSetState(oldRaster.Get());
  context_->OMSetBlendState(oldBlend.Get(),blendFactor,mask);
  context_->OMSetDepthStencilState(oldStencil.Get(),reference);
  context_->GenerateMips(combined.Get());
  return S_OK;

}
// Included only by the embedded renderer. Retail rendering stays unchanged.
HRESULT Renderer::queue_embedded_records(const NativePreparedSubmission& submission,
 const FixedState& frame, std::uint64_t primaryId,
 const OwnedVisualSurface* secondary, NativeGeometryResult* result) {
 if(native_shadow_collecting_)return queue_native_records(submission,frame,nullptr,result);
 if(submission.wound_surface_interface && !secondary)
  return native_geometry_failure(result,E_INVALIDARG,"embedded.records_wound_surface");
 if(!submission.parts||!submission.pose||!submission.world_to_clip)
  return native_geometry_failure(result,E_INVALIDARG,"embedded.records_identity");
 for(UINT i=0;i<submission.count;++i) {
  const auto* part=submission.parts[i];
  if(!part||!part->source)
   return native_geometry_failure(result,E_INVALIDARG,"embedded.records_part");
  const auto& source=*part->source;
  NativeGeometryView view=source;
  const auto& values=part->values;
  view.prepared_identity=submission.identity;
  view.prepared_identity.part_index=source.prepared_identity.part_index;
  view.world.pose=submission.pose;view.world.owner=&submission.pose->owner;
  view.world.world_to_clip=*submission.world_to_clip;view.object_to_clip=*submission.world_to_clip;
  view.world.object_to_world=submission.pose->root_to_world;view.world.shape=submission.pose->shape;
  view.contribution=part->contribution;view.bounds_minimum=part->bounds.minimum;view.bounds_maximum=part->bounds.maximum;
  view.contact_world_height=submission.pose->contact_world_height;
  view.flags=values.flags;view.default_diffuse=values.default_diffuse;view.default_specular=values.default_specular;
  view.lighting.enabled=values.lighting_enabled;view.lighting.material_alpha=values.alpha;
  view.lighting.material_diffuse=values.diffuse;view.lighting.emissive=values.emissive;view.lighting.specular=values.specular;
  view.u_shift=values.u_shift;view.v_shift=values.v_shift;
  view.ordering=static_cast<NativeOrdering>(values.ordering);
  view.owned_fixed_state.specular_enable=values.specular_enable;
  const auto state=native_owned_submission_state(frame,view.owned_fixed_state);
  HRESULT hr=S_OK;
  if(submission.wound_surface_interface) {
   view.wound_only=true;
   hr=queue_embedded_wound(view,state,*secondary,result);
  }
  else if(!secondary || source.owned_texture.identity!=primaryId)hr=queue_native_owned(view,state,result);
  else if(d3d12_) {
      portrait_composition::Request request(portrait_composition_sample_.get(),
                                            portrait_composition::Path::records,
                                            view.interface_preview);
      D3D12TextureRef primary,overlay;
   std::uint64_t backing=0;
   hr=get_native_owned_texture_d3d12(source.owned_texture,primary,backing,result,true);
   NativeOwnedTextureView second{};
   second.identity=secondary->id;second.generation=secondary->generation;second.surface=secondary;
   if(SUCCEEDED(hr))hr=get_native_owned_texture_d3d12(second,overlay,backing,result,true);
   if(FAILED(hr))return hr;
   auto& layers=embedded_figure_layers_[{primaryId,secondary->id}];
   if(!layers.texture12||layers.primary_generation!=source.owned_texture.generation||
      layers.secondary_generation!=secondary->generation) {
    hr=flush_native();if(FAILED(hr))return hr;
    D3D12TextureRef combined;
    hr = request.compose(
        *d3d12_,
        { primaryId, source.owned_texture.generation, secondary->id, secondary->generation },
        primary, overlay,
        [&] { return compose_embedded_figure_texture_d3d12(primary, overlay, combined); });
    if(hr!=S_OK)return native_geometry_failure(result,FAILED(hr)?hr:E_PENDING,"embedded.records_layers_d3d12");
    layers.texture12=std::move(combined);
    layers.primary_generation=source.owned_texture.generation;layers.secondary_generation=secondary->generation;
   }
   else
       request.stock_hit();
   hr=queue_native_impl(view,state,nullptr,result,false,nullptr,
       std::uint64_t(reinterpret_cast<std::uintptr_t>(layers.texture12.get())),1,false,0,nullptr,&layers.texture12);
  }
  else {
   ComPtr<ID3D11ShaderResourceView> primary, overlay;
   std::uint64_t backing=0;
   hr=get_native_owned_texture(source.owned_texture,primary,backing,result,true);
   NativeOwnedTextureView second{};
   second.identity=secondary->id;second.generation=secondary->generation;second.surface=secondary;
   if(SUCCEEDED(hr))hr=get_native_owned_texture(second,overlay,backing,result,true);
   if(FAILED(hr))return hr;
   auto& layers=embedded_figure_layers_[{primaryId,secondary->id}];
   if(!layers.texture||layers.primary_generation!=source.owned_texture.generation||
      layers.secondary_generation!=secondary->generation) {
    hr=compose_embedded_figure_texture(primary.Get(),overlay.Get(),layers.texture);
    if(FAILED(hr))return hr;
    layers.primary_generation=source.owned_texture.generation;layers.secondary_generation=secondary->generation;
   }
   hr=queue_native_impl(view,state,nullptr,result,false,layers.texture.Get(),
       std::uint64_t(reinterpret_cast<std::uintptr_t>(layers.texture.Get())),1,false,0,nullptr);
  }
  if(FAILED(hr)) {
   if(result && !result->failure_operation)
    native_geometry_failure(result,hr,"embedded.records_part_submit");
   return hr;
  }
 }
 return S_OK;
}
HRESULT Renderer::queue_embedded_figure(const NativeGeometryView& view,
 const FixedState& state, ID3D11ShaderResourceView* primary,
 ID3D11ShaderResourceView* secondary, const NativeWorldLighting* lighting,
 const std::vector<RetainedWorldPointLight>& lights,
 const OwnedVisualSurface* primarySurface, const OwnedVisualSurface* secondarySurface, bool may_batch) {
 if(d3d12_ && (primary || secondary))return E_INVALIDARG;
 const bool registryPreview = view.skn_material.identity && view.owned_texture.identity;
 portrait_composition::Request request(d3d12_ && primarySurface && secondarySurface &&
                                               !registryPreview
                                           ? portrait_composition_sample_.get()
                                           : nullptr,
                                       portrait_composition::Path::figure, view.interface_preview);
 EmbeddedFigureRun::Figure figure;
 figure.interface_space = d3d12_ && scene_composited_ && !hit_test_active_ && !native_shadow_collecting_;
 figure.ordered = view.ordering == NativeOrdering::preserve;
 figure.lit = lighting || view.lighting.enabled;
 figure.preview = view.interface_preview || map_preview_marker_collecting_;
 figure.world = view.world.enabled || view.world.record_revision;
 figure.second_texture = secondarySurface != nullptr;
 figure.registry_material = view.skn_material.identity || view.owned_texture.identity;
 const std::uint64_t surfaceId = primarySurface ? primarySurface->id : 0;
 const std::uint64_t surfaceGeneration = primarySurface ? primarySurface->generation : 0;
 const bool batched = may_batch && embedded_render_thread_active() && EmbeddedFigureRun::may_wait(figure) &&
     configured_boolean(debug_overlay_.config(), "batch_interface_figures", true);
 // Waiting figures were submitted before any UI pending now.
 if (!batched || has_pending_ui() || !embedded_figure_run_.accepts(surfaceId, surfaceGeneration))
  finish_embedded_figure_run();
 HRESULT hr = S_OK;
 if (!embedded_figure_run_.active()) {
  if (has_pending_ui()) hr = flush_ui();
  if (SUCCEEDED(hr)) hr = flush_native();
 }
 if (FAILED(hr)) return hr;
 if (batched) embedded_figure_run_.reserve();
 NativeQueueCheckpoint checkpoint;
 if (batched && !checkpoint_native(checkpoint)) return E_FAIL;
 frame_waits::interface_figures.fetch_add(1, std::memory_order_relaxed);
 const auto savedLighting=native_world_lighting_;
 const bool savedValid=native_world_lighting_valid_;
 const bool softFigure = view.interface_preview && lighting && lighting->soft_figure();
 std::vector<NativePointLightGpu> studioLights;
 const auto savedGlowCount=emissive_published_;
 bool usingStudioLights=false;
 const auto savedLights=lighting && !softFigure?native_point_light_inputs_:std::vector<RetainedWorldPointLight>{};
 double worldTime=0; bridge_current_world_time(worldTime);
 const auto restoreLighting=[&]{
  if (lighting) {
   if (softFigure) {
    if (usingStudioLights) {
     native_point_lights_.swap(studioLights);
     native_point_lights_dirty_=true;
     emissive_published_=savedGlowCount;
    }
    apply_native_lighting(savedLighting);
   }
   else {
    set_native_world_lighting(savedLighting);
    set_native_point_lights(savedLights,worldTime);
   }
   native_world_lighting_valid_=savedValid;
  }
 };
 struct Restore { decltype(restoreLighting)& run; ~Restore(){run();} } restore{restoreLighting};
 // Studio fills use the existing native lamp loop. Swap only rendered lamp values;
 // particle sources, shadow slots and the world's logical lights stay with the map.
 if (softFigure) {
  if (!apply_native_lighting(*lighting)) return E_FAIL;
  studioLights.reserve(lights.size());
  for (const auto& fill : lights) {
   NativePointLightGpu gpu{};
   gpu.center_inverse_radius_squared={fill.center[0],fill.center[1],fill.center[2],1.f/(fill.radius*fill.radius)};
   gpu.color={fill.color[0],fill.color[1],fill.color[2],0.f};
   studioLights.push_back(gpu);
  }
  native_point_lights_.swap(studioLights);
  emissive_published_=0;
  native_point_lights_dirty_=true;
  usingStudioLights=true;
 } else if (lighting && (!set_native_world_lighting(*lighting) ||
     !set_native_point_lights(lights, worldTime))) return E_INVALIDARG;
 ComPtr<ID3D11ShaderResourceView> combined;
 if (!d3d12_ && primary && secondary) {
  hr=compose_embedded_figure_texture(primary,secondary,combined);
  if(FAILED(hr))return hr;
  primary=combined.Get();
 }
 if (registryPreview)
 {
     // A registry/SKN preview carries its own textures and alpha/depth/cull state.
  // Captured FIG atlases and wounds must not replace them on either backend.
  const auto ownedState = native_owned_submission_state(state, view.owned_fixed_state);
  hr = queue_native_owned(view, ownedState);
 } else if(d3d12_) {
  D3D12TextureRef texture,overlay;
  std::uint64_t backing=0;
  if(primarySurface) {
   NativeOwnedTextureView ownedPrimary{};
   ownedPrimary.identity=primarySurface->id;
   ownedPrimary.generation=primarySurface->generation;
   ownedPrimary.surface=primarySurface;
   hr=get_native_owned_texture_d3d12(ownedPrimary,texture,backing,nullptr,true);
   if(FAILED(hr))return hr;
  }
  if(primarySurface && secondarySurface) {
   NativeOwnedTextureView ownedSecondary{};
   ownedSecondary.identity=secondarySurface->id;
   ownedSecondary.generation=secondarySurface->generation;
   ownedSecondary.surface=secondarySurface;
   hr=get_native_owned_texture_d3d12(ownedSecondary,overlay,backing,nullptr,true);
   if(FAILED(hr))return hr;
   D3D12TextureRef composed;
   const portrait_composition::SurfacePair pair{ primarySurface->id, primarySurface->generation,
                                                 secondarySurface->id,
                                                 secondarySurface->generation };
   portrait_composition::Key key{ pair, {}, {} };
   const bool cacheable = portrait_composition::drawing_portrait &&
                          portrait_composition::cache_enabled() && pair.primary &&
                          pair.primary_generation && pair.secondary && pair.secondary_generation &&
                          portrait_composition::read_shape(*d3d12_, texture, key.primary) &&
                          portrait_composition::read_shape(*d3d12_, overlay, key.secondary);
   hr = portrait_composition_cache_.resolve(
       cacheable ? &key : nullptr, texture, overlay, composed,
       [&] {
           return request.compose(*d3d12_, pair, texture, overlay, [&] {
               return compose_embedded_figure_texture_d3d12(texture, overlay, composed);
           });
       },
       [&] { request.stock_hit(); });
   if(hr!=S_OK)return FAILED(hr)?hr:E_PENDING;
   texture=std::move(composed);
  }
  if(texture)hr=queue_native_impl(view,state,nullptr,nullptr,false,nullptr,
      std::uint64_t(reinterpret_cast<std::uintptr_t>(texture.get())),1,false,0,nullptr,&texture);
  else hr=queue_native_direct(view,state,nullptr);
 } else hr=queue_native_direct(view,state,primary);
 if (batched) {
  // The next figure, or whatever other work follows, draws this one.
  if (SUCCEEDED(hr)) embedded_figure_run_.append(surfaceId, surfaceGeneration);
  else rollback_native(checkpoint);
  return hr;
 }
 frame_waits::interface_figure_flushes.fetch_add(1, std::memory_order_relaxed);
 if (SUCCEEDED(hr)) hr=flush_native();
 if (FAILED(hr)) discard_native();
 return hr;
}
