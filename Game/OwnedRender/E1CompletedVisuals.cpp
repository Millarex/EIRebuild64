#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../../stdafx.h"
#include "E1VisualFrame.h"
#include "E1Scene.h"
#include "E3Combat.h"
#include "../World/WorldClient.h"
#include "../World/WorldServer.h"
#include "../World/Object3DClientSpecific.h"
#include "../Units/Unit.h"
#include "../Encounters/ModEncounter.h"
#include "../LiveObserver/LiveObserver.h"
#include "../Units/UnitClientSpecific.h"
#include "embedded_host.h"
#include "environment_asset.h"
#include "astral_rift.h"

namespace OwnedRender {
namespace {
owned::MaterialCpuAsset completedMaterial(const CMaterial& source) {
    const auto& m=source.GetMaterial();
    owned::MaterialCpuAsset value;
    value.source=owned::MaterialValueSource::completed_native;
    value.diffuse={m.diffuse.r,m.diffuse.g,m.diffuse.b,m.diffuse.a};
    value.ambient={m.ambient.r,m.ambient.g,m.ambient.b,m.ambient.a};
    value.emissive={m.emissive.r,m.emissive.g,m.emissive.b,m.emissive.a};
    value.specular={m.specular.r,m.specular.g,m.specular.b,m.specular.a};
    value.power=m.power;
    D3DCOLORVALUE recent{},oldest{};
    if(source.GetStoredEmissive(recent,oldest)) {
        value.has_previous_highlight_emissive=value.has_oldest_highlight_emissive=true;
        value.previous_highlight_emissive={recent.r,recent.g,recent.b,recent.a};
        value.oldest_highlight_emissive={oldest.r,oldest.g,oldest.b,oldest.a};
    }
    return value;
}
bool sameMaterial(const owned::MaterialCpuAsset& a,const owned::MaterialCpuAsset& b) {
    return a.diffuse==b.diffuse && a.ambient==b.ambient && a.emissive==b.emissive &&
        a.specular==b.specular && a.power==b.power &&
        a.has_previous_highlight_emissive==b.has_previous_highlight_emissive &&
        a.previous_highlight_emissive==b.previous_highlight_emissive &&
        a.has_oldest_highlight_emissive==b.has_oldest_highlight_emissive &&
        a.oldest_highlight_emissive==b.oldest_highlight_emissive;
}
}

// Synchronous completed source values. No game object or mutable material is
// retained by c74; unchanged parts neither allocate nor publish an assembly.
bool E1CompleteVisualAppearance(CObject3DClientSpecific& specific,
    owned::VisualResourceIncarnation resource) noexcept try {
    auto& scene=E1Scene().Scene();
    const auto reject=[&](const char* reason) {
        scene.visual_reject(resource,owned::RetainedVisualStatus::unsupported_appearance,
            reason,"host.completed_appearance");
        return false;
    };
    const auto source=scene.visual_assembly(resource);
    if(!source)return reject("appearance.completed_assembly");
    const auto& previous=*source;
    std::shared_ptr<owned::VisualAssemblyAsset> changed;
    for(std::size_t i=0;i<source->parts.size();++i) {
        const auto& part=source->parts[i];
        auto* material=specific.FindMaterial(static_cast<ETypeIDs>(part.texture_type),
            static_cast<ETypeIDs>(part.material_type));
        // Generated GPU clumps inherit visibility/material from their real
        // veil node; they are not additional mutable host figures.
        const auto& figureName=owned::astral_clumps(previous,part) && previous.skeleton &&
            part.skeleton_node<previous.skeleton->nodes.size() ?
            previous.skeleton->nodes[part.skeleton_node].name : part.name;
        auto* figure=specific.FindFigure(figureName.c_str());
        if(!material || !figure)return reject("appearance.completed_part");
        auto value=completedMaterial(*material);
        const bool hidden=figure->CheckFlag(FIG_HIDDEN) || part.geometry->indices.empty();
        const auto flags=material->CheckFlag(MAT_USE_SPECULAR)?MAT_USE_SPECULAR:0;
        if(sameMaterial(value,*previous.parts[i].material) &&
           hidden==previous.parts[i].explicitly_hidden && flags==previous.parts[i].material_flags)continue;
        if(!changed)changed=std::make_shared<owned::VisualAssemblyAsset>(previous);
        auto& target=changed->parts[i];
        target.material=std::make_shared<owned::MaterialCpuAsset>(std::move(value));
        target.explicitly_hidden=hidden;target.material_flags=flags;
    }
    if(changed) {
        // Complete publication before visual_frame_value takes its immutable
        // snapshot: admission, merged parts, depth and colour see one value.
        if(!scene.visual_publish_assembly(resource,std::move(changed),false))
            return reject("appearance.completed_publish");
    }
    return true;
} catch(...) {
    E1Scene().Scene().visual_reject(resource,owned::RetainedVisualStatus::unsupported_appearance,
        "appearance.completed_exception","host.completed_appearance");
    return false;
}

// Capture only on the synchronous host seam, before either depth or colour.
// The retained scene still owns completed object poses; changing a frame's
// rendering class must never switch the scene to the retail route evaluator.
namespace {
bool completeVisualFrame(owned::RetainedVisualFrame& frame, bool combat) noexcept try {
    if (combat) E3CombatCatalog();
    for(auto& sample:frame.entities) {
        if(sample.status!=owned::RetainedVisualStatus::ready || !sample.assembly)continue;
        auto* object=theWorld.GetMapObject(sample.resource.signed_id);
        if(!object || object->WhoAmI()!=HPC_UNIT)continue;
        const auto current=E1Scene().Resource(object);
        if(current.serial!=sample.resource.serial)return false;
        auto* unit=static_cast<CUnit*>(object);
        if (combat) E3CombatPublishUnit(unit);
        sample.completed_pose=true;
        if (sample.assembly->main_hero_visual) sample.physique = unit->VisualPhysiqueInput();
        if (sample.assembly->main_hero_visual && theWorldServer.GetMapObjectManager()) {
            auto* actor = theWorldServer.GetUnit(unit->GetID());
            const double dt = actor ? theWorld.GetRenderTimeSegments()-actor->rideTransitionTick : 0;
            const bool exiting = actor && actor->ridingHorse<0 && actor->dismountHorse>=0 && dt>=0 && dt<CUnit::rideDismountTicks;
            const int horseId = actor ? (exiting ? actor->dismountHorse : actor->ridingHorse) : -1;
            if (horseId>=0) {
                const auto it=std::find_if(frame.entities.begin(),frame.entities.end(),[horseId](const auto& other) {
                    return other.resource.signed_id==horseId && other.status==owned::RetainedVisualStatus::ready;
                });
                if (it!=frame.entities.end()) {
                    const bool transition=actor->RidingTransition(theWorld.GetRenderTimeSegments());
                    const auto* mountedHorse=theWorldServer.GetUnit(horseId);
                    sample.riding_calm=!transition && mountedHorse && !mountedHorse->IsMoving() && !mountedHorse->IsDead();
                    const float progress=actor->RidingTransitionProgress(theWorld.GetRenderTimeSegments());
                    auto seat=it->object_pose.position;
                    if(transition) {
                        // The clip carries the pelvis from the near flank to
                        // the back. Correct the approach/landing offset for this ground.
                        const auto* horse=theWorld.GetMapObject(horseId);
                        if(horse) {
                            const auto axis=horse->GetXAxis();
                            float edge=exiting?progress:1-progress;
                            edge=std::clamp((edge-.4f)/.6f,0.f,1.f);
                            edge=edge*edge*(3-2*edge);
                            seat[0]+=edge*(sample.object_pose.position[0]-seat[0]-axis.x*actor->rideFlank*.76f);
                            seat[1]+=edge*(sample.object_pose.position[1]-seat[1]-axis.y*actor->rideFlank*.76f);
                            seat[2]+=edge*(sample.object_pose.position[2]-seat[2]-axis.z*actor->rideFlank*.76f);
                        }
                        sample.rideProgress=progress;
                        sample.rideTransition=actor->RidingTransitionClip(theWorld.GetRenderTimeSegments());
                    } else {
                        seat[2]+=.55f;
                        if (it->assembly && it->assembly->environment_source) {
                            const auto& view=it->assembly->environment_source->view;
                            if (view.clip.rfind("tack_held_",0)==0) {
                                sample.mountClip=view.clip;
                                sample.mountTime=view.seconds;
                            }
                        }
                    }
                    sample.object_pose.position=seat;
                    sample.object_pose.quaternion=it->object_pose.quaternion;
                    sample.pose.root=seat;
                    sample.pose.root_rotation=sample.object_pose.quaternion;
                    sample.pose.root_rotation_valid=true;
                    sample.riding=true;
                }
            }
        }
        sample.values.unit=true;
        sample.values.dead=unit->IsDead()!=FALSE;
        sample.values.invisible=unit->IsInvisible()!=FALSE;
        sample.values.pose=static_cast<std::uint8_t>(unit->GetCurrentPose());
        sample.values.moving=unit->IsMoving()!=FALSE;
        sample.values.locomotion=unit->GetUserUnitStats()->cLocomotion;
        sample.values.target_half_extent={unit->GetBoundingVolume().ptMax.x,
            unit->GetBoundingVolume().ptMax.y};
        if (auto* specific=dynamic_cast<CUnitClientSpecific*>(unit->GetUnitSpecific())) {
            sample.values.fade_alpha=specific->GetFadeOutAlpha();
            specific->PopulateOwnedVisibility(sample.visibility,sample.selection,sample.pose.phase);
        }
        sample.visibility.casts_shadow=object->CheckFlag(OBJ_NOSHADOW)==0;
        sample.values.object_flags=(sample.values.object_flags&~0x00400000u)|
            ((object->CheckFlag(UNIT_VISIBLE)||ModEncounter::Draw(*object))?0x00400000u:0u);
        // Both the skeleton and its bounds retain the exact host quaternion,
        // complection, animation phase and placement already in object_pose.
    }
    return true;
} catch(...) {
    owned::embedded_report_render_failure("object_render_plan_failure","embedded.completed_visuals");
    return false;
}
}
bool E1CompleteVisualFrame(owned::RetainedVisualFrame& frame) noexcept {
    const bool completed=completeVisualFrame(frame, true);
    if(completed)LiveObserver::ObserveVisuals(frame);
    return completed;
}
bool E1CompleteAmbientFrame(owned::RetainedVisualFrame& frame) noexcept {
    return completeVisualFrame(frame, false);
}
}
