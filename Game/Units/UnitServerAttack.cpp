#include "StdAfx.h"
#include "../Diagnostics/CorePerf.h"
#include "../../Navigation/SearchTurn.h"
#include "UnitServer.h"
#include "../Combat/NewCombatRules.h"
#include "../Combat/MeleeOverlap.h"
#include "../Combat/CombatFeed.h"
#include "../Encounters/ModFinalGolem.h"
#include "../Diagnostics/EngineDiagnostics.h"
#include "../Modding/ModPackage.h"
#include "../Combat/ModMonsterProjectiles.h"
#include "../Combat/ModConditionalCombat.h"
#include "../Items/ModEquipmentSwitch.h"
#include "../Combat/ModAttackTiming.h"
#include "../Scripting/ModScriptMotion.h"
#include "../Items/ModItemSpellPolicy.h"
#include "../Magic/EffectSpell.h"
#include "../Rpg/ModStatRules.h"
#include "../Rpg/Talents.h"
#include "../World/StuffMapObjects.h"
#include <cmath>
#include "../Players/PlayerServer.h"
#include "../Math/RandomGen.h"
#include "../Effects/EffectManager.h"
#include "../AI/aiSettings.h"
// CUnitServer: проверка, планирование и проведение атаки.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
namespace {
// Additional unit melee separation, shared by approach and attack planning.
constexpr float FP_MELEE_SPACING = 0.15f;

bool IsEquippedRangedWeapon(CItemWeapon *weapon)
{
    if (!weapon)
        return false;
    const ERPGWeaponTypes type = weapon->GetWeaponType();
    if (type == RPGWST_BOW || type == RPGWST_CROSSBOW)
        return true;
    const CModPackage *mod = ModRuntime::Current();
    return mod && mod->SpellAddon().Feature23() == 1 &&
           (type == RPGWST_HANDS3 || type == RPGWST_HANDS7);
}
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::IsFlyingBlow(CItemWeapon *weapon)
{
    if (!weapon)
        return false;
    const auto type = weapon->GetWeaponType();
    const auto *mod = ModRuntime::Current();
    return IsEquippedRangedWeapon(weapon) ||
           ((type == RPGWST_HANDS3 || type == RPGWST_HANDS7) && mod && mod->CombatSetting("JMVAttacks"));
}
/////////////////////////////////////////////////////////////////////////////////////
// коэффициент прозрачности, начианая с которого возможна атака
const float FP_MIN_ATTACK_OPACITY = 0.1f;
/////////////////////////////////////////////////////////////////////////////////////
// N_MAXIMUM_HIT_FRAME - максимальное значение кадра в анимации на котором наносится удар
const int N_MAXIMUM_HIT_FRAME = 16;
/////////////////////////////////////////////////////////////////////////////////////
const float FP_CHECK_VISIBILITY_HEIGHT = 1; // высота точки над террейном в которую
const float FP_MINIMAL_DISTANCE_TO_POU =
    0.2f; // максимально допустимое расстояние до точки использования
// трейсится луч в случае необходимости прямой видимости цели для спела
/////////////////////////////////////////////////////////////////////////////////////
static const char* AttackAnimationName(CUnit* unit, SL0AnimationSeq& animation)
{
    if (animation.IsEmpty()) return nullptr;
    const DWORD startId = animation.GetStartId(0);
    if (startId == 0xffffffffu) return nullptr;
    const SADEntry* entry = unit->GetAnimationByIndex(startId);
    return entry ? entry->pszAnimationName : nullptr;
}

static bool UsesNativeAttackPhase(const SUnitCommand& current)
{
    auto* mod = ModRuntime::Current();
    return mod && mod->CombatSetting("JMVAttacks") != 0 && current.cmd == UC_ATTACK;
}

static bool UsesNativeOrdinaryImpact(CUnit* unit, const SUnitCommand& current, SL0AnimationSeq& animation)
{
    auto* mod = ModRuntime::Current();
    if (!mod || animation.IsEmpty()) return false;
    const DWORD startId = animation.GetStartId(0);
    if (startId == 0xffffffffu) return false;
    const SADEntry* entry = unit->GetAnimationByIndex(startId);
    return ModAttackTiming::UsesImpactFrame(mod->CombatSetting("JMVAttacks") != 0,
        current.cmd == UC_ATTACK, ModSkills::Slot(current.dwParam) >= 0,
        entry ? entry->pszAnimationName : nullptr);
}

void CUnitServer::L1ExecAttack()
{
    const CMapObjectPtr attackTarget = curCommand.pTarget;
    const bool nativeAttackPhase = UsesNativeAttackPhase(curCommand);
    StartPowerHitGlow(GetWorldBase()->GetSegmentTimeCounter());
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    int nTime = pWS->GetSegmentTimeCounter();
    CAIFullRoute &segment = path.curSegment;
    if (nTime == nAttackParamsSetTime)
        lpUnit->RecalcAIParams();
    if (nTime == level1Command.nTimeStrikeMoment)
    {
        L0StartAnimation(level1Command.attackAnimation);
        // start casting effect
        if (level1Command.bCast && lpUnit->GetRaceModel()->dwCastingType != 0)
        {
            CEffectParticle *pParticle;
            pParticle = (CEffectParticle *)((CEffectManager *)theWorldServer.GetEffectManager())
                            ->CreateData(ETypeIDs(HPC_EFFECTPARTICLE));
            switch (level1Command.castType)
            {
            case RPGMST_FIRE:
                pParticle->typeID = PTID_CASTINGFIRE;
                break;
            case RPGMST_LIGHTNING:
                pParticle->typeID = PTID_CASTINGELECTRICITY;
                break;
            case RPGMST_ACID:
                pParticle->typeID = PTID_CASTINGACID;
                break;
            case RPGMST_ILLUSION:
                pParticle->typeID = PTID_CASTINGILLUSION;
                break;
            case RPGMST_DIVINATION:
                pParticle->typeID = PTID_CASTINGDIVINATION;
                break;
            case RPGMST_ENCHANTMENTS:
                pParticle->typeID = PTID_CASTINGENCHANTMENT;
                break;
            case RPGMST_HEALING:
                pParticle->typeID = PTID_CASTINGHEALING;
                break;
            case RPGMST_DOMINATION:
                pParticle->typeID = PTID_CASTINGDOMINATION;
                break;
            default:
                pParticle->typeID = PTID_CASTING;
                break;
            }
            pParticle->fpScale = 1;
            pParticle->Attach(lpUnit->GetID());
            pWS->AddEffect(pParticle);
            pCastParticle = pParticle;
        }
    }
    const bool ordinaryImpact = UsesNativeOrdinaryImpact(lpUnit, curCommand, level1Command.attackAnimation);
    int finishTime = level1Command.nHitTime;
    if (nativeAttackPhase && !level1Command.attackAnimation.IsEmpty())
        if (auto* mod = ModRuntime::Current())
        {
            const auto& animation = level1Command.attackAnimation.animations[0];
            const char* plannedName = AttackAnimationName(lpUnit, level1Command.attackAnimation);
            if (ModAttackTiming::IsDatName(plannedName))
            {
                // Planned strikes own lifetime only; delivery queries the live animation after the phase.
                const auto lifetimeStrikes = mod->DualStrikes(plannedName, animation.nLength);
                for (const auto& strike : lifetimeStrikes)
                {
                    int when = level1Command.nTimeStrikeMoment + strike.first;
                    finishTime = (std::max)(finishTime, when + 1);
                }
            }
        }
    if (nTime >= finishTime)
    {
        if (nativeAttackPhase)
            LcAttackCallback(level1Command.eAttackLocation, level1Command.bCalledShot, false, AttackCallbackOrigin::Original);
        else if(!ordinaryImpact){
            ASSERT(nTime == level1Command.nHitTime);
            LcAttackCallback(level1Command.eAttackLocation, level1Command.bCalledShot);
        }
        // convert current state to simple non interruptable idle
        level1Command.Clear();
        if (eL1State == UL1_ATTACK)
        {
            L1SetPhase(UL1_SPECIAL);
            if (curCommand.IsAttack() && !attackTarget.IsEmpty() && attackTarget->WhoAmI()==HPC_UNIT &&
                !attackTarget->IsDead() && HasBodyMeleeAttack())
                meleeRecoveryTarget=attackTarget->GetID();
        }
        L1StandStill();
        if (!nativeAttackPhase) return;
    }
    else // set new position and orientation
    {
        CWorldServer *pWS = (CWorldServer *)GetWorld();
        CPlot3D pos, vec;
        float fpSpeed;
        bool bRotating;
        int nCheckTileX, nCheckTileY;

        pos = lpUnit->GetCP();
        lpUnit->walker.GetPosition(pWS, segment, static_cast<float>(pWS->GetSegmentTimeCounter()), bRotating, pos, vec,
                                   fpSpeed, nCheckTileX, nCheckTileY);
        LowSetMoving(eL1State == UL1_MOVE);
        lpUnit->OrientInYDirection(vec, FALSE);
    }
    if (nativeAttackPhase)
    {
        const char* liveName = AttackAnimationName(lpUnit, level0Animation);
        if (ModAttackTiming::IsDatName(liveName))
        {
            if (attackTarget.IsEmpty() || attackTarget->IsDead())
            {
                L1CancelAttack(true);
                nCanAttackTime = 0;
                return;
            }
            if (level1Command.attackAnimation.IsEmpty()) return;
            if (auto* mod = ModRuntime::Current())
            {
                // Do not reuse the prephase result: the Lua provider may observe changed state.
                const auto deliveryStrikes = mod->DualStrikes(liveName, level1Command.attackAnimation.animations[0].nLength);
                for (const auto& strike : deliveryStrikes)
                {
                    if (level1Command.attackAnimation.IsEmpty()) break;
                    int when = level1Command.nTimeStrikeMoment + strike.first;
                    if (nTime == when)
                    {
                        UseAttackStart(attackTarget, level1Command.eAttackLocation, level1Command.bCalledShot, strike.second);
                        LcAttackCallback(level1Command.eAttackLocation, level1Command.bCalledShot, strike.second, AttackCallbackOrigin::Dual);
                        if (attackTarget.IsEmpty() || attackTarget->IsDead())
                        {
                            L1CancelAttack(true);
                            nCanAttackTime = 0;
                            return;
                        }
                    }
                }
            }
        }
        else if (ModAttackTiming::IsOrdinaryName(liveName))
            ModAttackTiming::ExecuteImpact(true,
                !attackTarget.IsEmpty() && !attackTarget->IsDead(), nTime, level1Command.nHitTime,
                [&] { UseAttackStart(attackTarget, level1Command.eAttackLocation, level1Command.bCalledShot); },
                [&] { LcAttackCallback(level1Command.eAttackLocation, level1Command.bCalledShot, false, AttackCallbackOrigin::Ordinary); });
    }
    else
    ModAttackTiming::ExecuteImpact(ordinaryImpact && UsesNativeOrdinaryImpact(lpUnit, curCommand, level0Animation),
        !curCommand.pTarget.IsEmpty() && !curCommand.pTarget->IsDead(), nTime, level1Command.nHitTime,
        [&] { UseAttackStart(curCommand.pTarget, level1Command.eAttackLocation, level1Command.bCalledShot); },
        [&] { LcAttackCallback(level1Command.eAttackLocation, level1Command.bCalledShot); });
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StartAttack(bool bPredictTarget, BYTE nSoundSet)
{
    ASSERT(L1IsInterruptable());
    level1Command.attackAnimation.SetSoundSet(nSoundSet);
    L1StartRotateAnimation();
    L1SetPhase(UL1_ATTACK);
    // если это не вырожденная атака (не каст в точку)
    if (level1Command.nTargetID != -1)
    {
        int nHitTime = bPredictTarget ? level1Command.nHitTime : 0;
        // set motion to attacking
        path.CreateAttack(GetWorldBase()->GetSegmentTimeCounter(), lpUnit, level1Command.nTargetID,
                          nHitTime, level1Command.nTimeStrikeMoment);
        lpUnit->LowNewRoute();
        LowSetMoving(FALSE);
    }
    else
    {
        path.CreatePointAttack(GetWorldBase()->GetSegmentTimeCounter(), lpUnit, level1Command.ptDir,
                               level1Command.nHitTime, level1Command.nTimeStrikeMoment);
        lpUnit->LowNewRoute();
        LowSetMoving(FALSE);
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// should clear pointer to target
void CUnitServer::L1CancelAttack(bool bAbortAnimation)
{
    if(auto*mod=ModRuntime::Current())mod->ForgetAttack(level1AP);
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    int nTime = pWS->GetSegmentTimeCounter();
    // if attack animation has begun then wait to its end, else stop everything
    if (!bAbortAnimation &&
        (nTime >= level1Command.nTimeStrikeMoment && !level0Animation.IsEndless()))
    {
        if (level1Command.attackAnimation.animations.GetSize() == 3)
        {
            // for complex animations with idling in the middle in this case we should
            // proceed to final stage of animation
            if (level0Animation.animations.GetSize() == 2)
            {
                SL0AnimationSeq anim = level1Command.attackAnimation;
                if (anim.animations[1].animationSpeed == UAS_FROZEN)
                {
                    anim.nStartSegment = nTime - anim.animations[0].nLength;
                    anim.animations[0].nLength += anim.animations[2].nLength;
                    anim.animations.SetSize(1);
                    anim.startIds.SetSize(1);
                    anim.cycleIds.SetSize(1);
                    L0StartAnimation(anim);
                }
            }
            else if (level0Animation.animations.GetSize() == 3)
            {
                SL0AnimationSeq anim = level1Command.attackAnimation;
                if (anim.animations[1].animationSpeed == UAS_FROZEN)
                {
                    anim.animations[0].nLength += anim.animations[2].nLength;
                    anim.nStartSegment = level0Animation.nStartSegment;
                    anim.animations.SetSize(1);
                    anim.startIds.SetSize(1);
                    anim.cycleIds.SetSize(1);
                    L0StartAnimation(anim);
                }
                else
                {
                    anim.nStartSegment = level0Animation.nStartSegment;
                    anim.animations.RemoveAt(1);
                    anim.startIds.RemoveAt(1);
                    anim.cycleIds.RemoveAt(1);
                    L0StartAnimation(anim);
                }
            }
        }
        L1SetPhase(UL1_SPECIAL);
    }
    else
        L1SetPhase(UL1_NONE);
    level1Command.Clear();
    L1StandStill();
}
/////////////////////////////////////////////////////////////////////////////////////
// current L1 command can be interrupted with new L1 command
bool CUnitServer::L1IsInterruptable()
{
    if (lpUnit->CheckFlag(UNIT_STUN))
        return false;
    if (bL1PlayingSuffer)
        return false;
    switch (eL1State)
    {
    case UL1_IDLE:
    case UL1_MOVE:
    case UL1_ROTATE:
    case UL1_NONE:
        return true;
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! SOME WEAPON PARAMS
/////////////////////////////////////////////////////////////////////////////////////
// get attack range of the current weapon. If there is no weapon, get Native Attack Weapon range
bool CUnitServer::EncounterAttackReady() {return eL1State==UL1_IDLE&&theWorldServer.GetSegmentTimeCounter()>=nCanAttackTime;}
float CUnitServer::GetCurrentWeaponRange()
{
    CItemWeapon *pWeapon = lpUnit->GetCurrentQWeapon();
    // «Глаза хищника»: стрелковому оружию дальше
    if (pWeapon)
        return pWeapon->GetRange() + (Talents::Has(rpgUnitStats, Talents::Hunter) && NewCombat::Shoots(pWeapon)
            ? NewCombat::Current().hunterRange : 0);
    else
        return rpgUnitStats.fpNAWRange;
}
/////////////////////////////////////////////////////////////////////////////////////
ERPGWeaponTypes CUnitServer::GetCurrentWeaponType() const
{
    CItemWeapon *pWeapon = lpUnit->GetCurrentQWeapon();
    if (pWeapon)
        return pWeapon->GetWeaponType();
    return rpgUnitStats.rpgNAWWeaponType;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::IsCurrentWeaponABow()
{
    return IsEquippedRangedWeapon(lpUnit->GetCurrentQWeapon());
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::HasRangedAttack()
{
    CItemWeapon *pWeapon = lpUnit->GetCurrentQWeapon();
    if (pWeapon)
        return IsCurrentWeaponABow();
    return rpgUnitStats.rpgNAWWeaponType != RPGWST_MAGIC && rpgUnitStats.fpNAWRange > 1;
}
/////////////////////////////////////////////////////////////////////////////////////
// вычисляет продолжительность одного периода атаки - от начала атакующего движения до
// возможности начать следующее в сегментах
int CUnitServer::GetAttackCycleTime(EUnitCommand cmd, CItemWeapon *pWeapon)
{
    if(auto*mod=ModRuntime::Current())if(mod->CombatSetting("UsePrototypeActionsForMobAttack"))return mod->AttackCycle(rpgUnitStats,*lpUnit,cmd==UC_ATTACK);
    // calc delay to next attack
    float fpAction = rpgUnitStats.action.fpEffectiveValue;
    if (fpAction != 0)
        fpAction = 15 / fpAction;
    int nAttackCycle = 0;
    if (cmd == UC_ATTACK)
    {
        int nActions = 60;
        if (pWeapon)
            nActions = pWeapon->GetActionPoints();
        else
            nActions = static_cast<int>(rpgUnitStats.fpNAWActionPoints);
        nAttackCycle = Float2Int(nActions * fpAction);
    }
    return nAttackCycle;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GetWeaponAttack(SRPGGeneralAttack &res) const
{
    int i;
    bool bHero = lpUnit->GetOwner() != 0;
    const auto *mod = ModRuntime::Current();
    const bool addonAttack = mod && mod->CombatSetting("JMVAttacks");
    if ((!bHero && !addonAttack) || (lpUnit->dwCurrentWeapon >= QI_MAX_WEAPONS) ||
        (lpUnit->lpQWeapons[lpUnit->dwCurrentWeapon] == NULL))
    {
        float fpDamage = rpgUnitStats.fpNAWDamageMin + rpgUnitStats.fpNAWDamageRnd;
        fpDamage = rpgUnitStats.GetModifiedDamage(lpUnit, fpDamage);
        for (i = 0; i < RPG_NUM_ATTACK_TYPES; i++)
            res.wAttacks[i] = Float2Int(rpgUnitStats.fpNAWAttacks[i] * fpDamage);
    }
    else
    {
        float fpAttacks[RPG_NUM_ATTACK_TYPES];
        CItemWeapon *pWeapon = lpUnit->lpQWeapons[lpUnit->dwCurrentWeapon];
        float fpDamage = pWeapon->GetDamageMax();
        fpDamage = rpgUnitStats.GetModifiedDamage(lpUnit, fpDamage);
        pWeapon->GetDamageDistribution(fpAttacks);
        for (i = 0; i < RPG_NUM_ATTACK_TYPES; i++)
            res.wAttacks[i] = Float2Int(fpDamage * fpAttacks[i]);
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GetSpellAttack(int nSpellNum, SRPGGeneralAttack &res)
{
    CSpell *pSpell = GetSpell(nSpellNum);
    ASSERT(pSpell);
    memset(&res, 0, sizeof(res));
    if (pSpell && !(ModRuntime::Current()&&(pSpell->GetSubtypeID()>>16)==SPELL_ID_VAMP&&3+pSpell->GetMagicSubtype()>=int(RPG_NUM_ATTACK_TYPES)))
        res.wAttacks[pSpell->GetAttackType()] = static_cast<WORD>(pSpell->GetPower());
    res.wToHit = 0x7fff;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! ATTACK CHECKS
/////////////////////////////////////////////////////////////////////////////////////
bool IsSpellCastingDirect(CWorldServer *pWS, CSpell *pSpell, CUnit *pWho, const CPlot3D &ptFrom,
                          CUnit *pTarget, const CPlot3D &ptTarget)
{
    if (!pSpell->IsRequireTrace())
        return true;
    CPlot3D ptDest;
    if (!pTarget)
    {
        ptDest = ptTarget;
        ptDest.z = FP_CHECK_VISIBILITY_HEIGHT + pWS->GetBridgeSurfaceZValue(ptDest.x, ptDest.y);
    }
    else
    {
        ptDest = pTarget->GetCP();
        ptDest.z = pTarget->GetUnitHeadHeight() + pTarget->CalcZ(ptDest.x, ptDest.y);
    }
    CPlot3D ptTest = ptFrom;
    if (pWho)
        ptTest.z = pWho->GetStandUnitHeadHeight() + pWho->CalcZ(ptTest.x, ptTest.y);
    CAIMap &aiMap = pWS->aiMap;
    if (aiMap.TraceRelief(ptTest, ptDest) < FP_MIN_ATTACK_OPACITY)
        return false;
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// определить нужно ли для команды cmd трассировать террейн и если да заполнить структуру
// info
bool CUnitServer::NeedReliefTrace(const SUnitBasicCmd &cmd, SUCTraceInfo &info)
{
    if (cmd.HasPointOfUse())
        return false;
    //
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CMapObject *pTarget = cmd.pTarget;
    if (cmd.IsCast())
    {
        CSpell *pSpell = GetSpell(cmd);
        ASSERT(pSpell);
        if (!pSpell || !pSpell->IsRequireTrace())
            return false;
        info.Clear();
        // trace to target point
        if (!pTarget || pTarget->WhoAmI() != HPC_UNIT) // pSpell->IsOnTile() ||
        {
            info.ptDest = cmd.ptTarget;
            info.ptDest.z = FP_CHECK_VISIBILITY_HEIGHT +
                            pWS->GetBridgeSurfaceZValue(info.ptDest.x, info.ptDest.y);
        }
        else
        {
            info.pTarget = (CUnit *)pTarget;
            info.fpMinDist2 = sqr(lpUnit->GetCollisionDistance() +
                                  ((CUnit *)pTarget)->GetCollisionDistance() + 0.3f);
        }
    }
    else
    {
        if (!pTarget || pTarget->WhoAmI() != HPC_UNIT)
        {
            // use science or something like that
            return false;
        }
        info.Clear();
        info.fpMinDist2 = 10;
        info.pTarget = (CUnit *)pTarget;
    }
    info.fpOurHeadH = lpUnit->GetStandUnitHeadHeight();
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::SetReliefTraceDest(SUCTraceInfo &info, const CPlot3D &ptUnitPos)
{
    if (info.pTarget)
    {
        info.ptDest = ptUnitPos;
        info.ptDest.z = info.pTarget->GetUnitHeadHeight() +
                        info.pTarget->CalcZ(ptUnitPos.x, ptUnitPos.y);
        info.pTarget = 0;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// осуществить проверку видимости цели из позиции ptFrom
bool CUnitServer::CheckRelief(SUCTraceInfo &info, const CPlot3D &ptFrom)
{
    if (info.pTarget)
    {
        info.ptDest = info.pTarget->GetUnitHeadPosition();
        info.pTarget = 0;
    }
    if (distanceXY2(info.ptDest, ptFrom) < info.fpMinDist2)
        return true;
    //
    CPlot3D ptTest = ptFrom;
    ptTest.z = info.fpOurHeadH + lpUnit->CalcZ(ptTest.x, ptTest.y);
    CAIMap &aiMap = ((CWorldServer *)GetWorld())->aiMap;
    if (aiMap.TraceRelief(ptTest, info.ptDest) < FP_MIN_ATTACK_OPACITY)
        return false;
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// check up mand // and distance to target for specified spell/wand
bool CUnitServer::IsCastPossible(const SUnitBasicCmd &cmd)
{
    SyncNpcMagicState();
    auto*mod=ModRuntime::Current();auto*skill=cmd.nQSpellNum>=0&&cmd.nQSpellNum<int(lpUnit->GetSpellSlotCount())?GetSpell(cmd.nQSpellNum):nullptr;
    ModSkills::Config manaSkill;
    const bool spellAddonMana = mod && mod->SpellAddon().Feature18() == 4 &&
        !(mod->SkillConfig(skill,manaSkill));
    if(!spellAddonMana&&!HasAISpellMana(cmd.nQSpellNum))return false;
    if(cmd.cmd==UC_CASTPOINT&&mod&&mod->PointSkill(skill)){ModSkills::Config config;if(mod->SkillConfig(skill,config))return CanRequestPointSkill(cmd.nQSpellNum,cmd.ptTarget);}
    bool nativeResult=true;
    CSpell *pSpell;
    int nQSpellNum = cmd.nQSpellNum;
    // when updating this code don`t forget about unit::checkiscastpossible
    if (nQSpellNum & 0x80000000)
    {
        // wand casting
        CItemQuick *pItem = GetSpellQuickItem(nQSpellNum);
        if (!pItem)
            return false;
        pSpell = pItem->GetSpell(0);
        if (!pSpell)
            return false;
        if (pItem->GetQuickItemType() == IDB_WAND && pSpell->GetManaCost() > pItem->GetMP())
            return false;
    }
    else
    {
        // spell casting
        pSpell = lpUnit->GetQSpell(nQSpellNum);
        if (!pSpell)
            return false;
        const bool checkMana = spellAddonMana
            ? rpgUnitStats.rpgNAWWeaponType != RPGWST_MAGIC : lpUnit->IsHero();
        const bool insufficient = spellAddonMana
            ? checkMana && double(pSpell->GetManaCost()) * rpgUnitStats.GetSpellAddonManaBonusMultiplier() >
                GetMapObjectServer()->GetCurrentMP()
            : pSpell->GetManaCost() * rpgUnitStats.GetManaBonusMultiplier() >
                GetMapObjectServer()->GetCurrentMP();
        if (checkMana && insufficient)
        {
            if (mod && mod->SpellAddon().Feature29() == 1 &&
                !IsIDofPersonage(lpUnit->GetID()))
                lpUnit->SetFlag(UNIT_FEEBLED);
            nativeResult=false;
        }
    }
    // LS applies an additional ordered mana check after the native ASI predicate.
    // Natural MAGIC bypasses f18 only; wands and non-NPC heroes keep their owners.
    if (mod && (!lpUnit->IsHero() || mod->CompanionSkillAI(*lpUnit)) &&
        cmd.IsCast() && nQSpellNum >= 0 && nQSpellNum < 8)
    {
        auto* owner = GetMapObjectServer();
        if (owner)
        {
            ModSkills::Config config;
            // Addon's Lua reader accepts IEEE values. Do not use the strict R01 cache.
            float cost = mod->SkillConfig(pSpell, config) ? config.Cost(pSpell->GetManaCost())
                : pSpell->GetManaCost() * rpgUnitStats.GetSpellAddonManaBonusMultiplier();
            if (cost < 0.0f) cost = 0.0f;
            if (!(cost <= owner->GetCurrentMP() + 0.0001f)) return false;
        }
    }
    // range checking is disabled
    return nativeResult;
}
/////////////////////////////////////////////////////////////////////////////////////
// calc distance for action for command
float CUnitServer::GetHitDist(const SUnitBasicCmd &cmd)
{
    float fpHitDist = 0; //, fpMinDist;
    if(ModRuntime::Current()&&cmd.HasPointOfUse()&&cmd.IsScience()&&!cmd.pTarget.IsEmpty()&&cmd.pTarget->WhoAmI()==HPC_LEVER)
        return 0.5f;
    if (cmd.HasPointOfUse())
        return FP_MINIMAL_DISTANCE_TO_POU;
    if(cmd.cmd==UC_CASTPOINT){auto*mod=ModRuntime::Current();auto*spell=GetSpell(cmd);if(mod&&mod->CombatSetting("JMVExplosiveShot")&&mod->PointSkill(spell))return (std::max)(0.f,GetCurrentWeaponRange());}
    CMapObject *pTarget = cmd.pTarget;
    switch (cmd.cmd)
    {
    case UC_CASTUNIT:
    case UC_CASTPOINT:
        if (!lpUnit->GetOwner() && rpgUnitStats.rpgNAWWeaponType == RPGWST_MAGIC)
            fpHitDist = rpgUnitStats.fpNAWRange;
        else
            fpHitDist = GetSpellRange(GetSpell(cmd));
        break;
    case UC_SKILL:
        if (cmd.IsLoot())
            fpHitDist = lpUnit->GetAttackDistance() + 0.3f * pTarget->GetAttackDistance();
        else
        {
            if (pTarget->WhoAmI() == HPC_UNIT)
                fpHitDist = lpUnit->GetCollisionDistance() +
                            ((CUnit *)pTarget)->GetCollisionDistance() + 0.6f;
            else
                fpHitDist = lpUnit->GetAttackDistance() + pTarget->GetAttackDistance() - 0.1f;
        }
        break;
    case UC_ATTACK:
    default:
        //
        if (pTarget->WhoAmI() == HPC_UNIT)
        {
            float fpWeaponRange = 0.6f;
            if (((CUnit *)pTarget)->GetOwner() && lpUnit->GetOwner())
                fpWeaponRange -= 0.4f;
            fpWeaponRange = Max(GetCurrentWeaponRange(), fpWeaponRange);
            // Retain melee reach, with room for the original body circles and
            // the approved spacing when the transverse radius was too small.
            const bool bodyMelee = cmd.cmd == UC_ATTACK && !HasRangedAttack() &&
                                   GetCurrentWeaponType() != RPGWST_MAGIC;
            auto& navigation = ((CWorldServer *)GetWorld())->aiMap.Navigation();
            fpHitDist = (bodyMelee ? navigation.Radius(lpUnit) : lpUnit->GetCollisionDistance()) +
                        (bodyMelee ? navigation.Radius((CUnit *)pTarget) :
                                     ((CUnit *)pTarget)->GetCollisionDistance()) + fpWeaponRange;
            if (bodyMelee) fpHitDist = Max(fpHitDist + FP_MELEE_SPACING,
                navigation.CollisionRadius(lpUnit) + navigation.CollisionRadius((CUnit *)pTarget) + FP_MELEE_SPACING);
        }
        else
        {
            const bool bodyMelee = cmd.cmd == UC_ATTACK && !HasRangedAttack() &&
                                   GetCurrentWeaponType() != RPGWST_MAGIC;
            const float body = bodyMelee ? ((CWorldServer *)GetWorld())->aiMap.Navigation().Radius(lpUnit) + 0.05f
                                        : lpUnit->GetAttackDistance();
            fpHitDist = body + pTarget->GetAttackDistance() + GetCurrentWeaponRange();
        }
        break;
    }
    return fpHitDist;
}
/////////////////////////////////////////////////////////////////////////////////////
// расстояние атаки для выбора между "короткой" и "длинной" атаками
float CUnitServer::GetCloseAttackDist(const SUnitBasicCmd &cmd)
{
    ASSERT(cmd.cmd == UC_ATTACK);
    float fpHitDist = 0;
    CMapObject *pTarget = cmd.pTarget;
    float fpAttackDistance = lpUnit->GetAttackDistance();
    fpHitDist = fpAttackDistance + pTarget->GetAttackDistance(); // + GetCurrentWeaponRange();
    if (pTarget && pTarget->WhoAmI() == HPC_UNIT)
    {
        // насколько монстр выпрыгивает во время атаки в единицах собственной длины ( 1 - монстр
        // выпрыгивает на половину собственной длины)
        float fpAttackKoef = rpgUnitStats.fpAttackDistance;
        const bool bodyMelee = !HasRangedAttack() && GetCurrentWeaponType() != RPGWST_MAGIC;
        auto& navigation = ((CWorldServer *)GetWorld())->aiMap.Navigation();
        if (bodyMelee) fpAttackDistance = navigation.Radius(lpUnit) + 0.05f;
        fpAttackDistance *= (1 + fpAttackKoef);
        fpHitDist = fpAttackDistance + (bodyMelee ? navigation.Radius((CUnit *)pTarget) :
                                                 ((CUnit *)pTarget)->GetCollisionDistance());
        if (bodyMelee) fpHitDist = Max(fpHitDist + FP_MELEE_SPACING,
            navigation.CollisionRadius(lpUnit) + navigation.CollisionRadius((CUnit *)pTarget) + FP_MELEE_SPACING);
    }
    return fpHitDist;
}
/////////////////////////////////////////////////////////////////////////////////////
// вернет TRUE, если в момент nSegment никакие юниты не будут мешать нанесению удара
// по pTarget в точке ptTarget из текущего положения юнита
// можно использовать список потенциально видимых юнитов для проверки на столкновения так как
// атаковать можно только видимого юнита ( по крайней мере способом для которого необходима
// проверка AttackIsDirect()
bool CUnitServer::AttackIsDirect(const SUnitBasicCmd &cmd, const CPlot3D &ptTarget, int nSegment)
{
    float fpDist2;
    if (((CUnit *)cmd.pTarget) == lpUnit)
        return true;

    if (cmd.HasPointOfUse())
        return true;
    // CRAP (actually this should account vision) ai units can not attack from too far
    if (!lpUnit->GetOwner() && !cmd.pTarget.IsEmpty())
    {
        float fpSight = Max(GetVisionSense(), GetLifeSense()) * 1.05f;
        if (distanceXY2(lpUnit->GetCP(), ptTarget) > sqr(fpSight))
            return false;
    }
    //
    if (!cmd.IsCast())
    {
        // here we get an attack/skill, check if we are not using a bow or a long range weapon
        // then no units should be on the path
        if (cmd.cmd == UC_SKILL ||
            (cmd.IsAttack() && (!IsCurrentWeaponABow() && GetCurrentWeaponRange() < 3)))
        {
            CPlot3D ptVec1, ptVec2;
            ptVec1 = ptTarget - lpUnit->GetCP();
            fpDist2 = fabs2(ptVec1);
            ptVec1 /= fpDist2;
            ptVec2.x = ptVec1.y;
            ptVec2.y = -ptVec1.x;
            ptVec2.z = 0;
            ptVec2 /= fabs(ptVec2);
            CMapObjectPtrList &list = *logic.environment.GetUnitsList();
            for (POSITION pos = list.GetHeadPosition(); pos;)
            {
                CUnit *pUnit = (CUnit *)list.GetNext(pos);
                if (pUnit == cmd.pTarget)
                    continue;
                if (pUnit->IsDead())
                    continue;
                float fpC1, fpC2;
                CPlot3D ptToUnit = pUnit->GetFuturePosition(nSegment) - lpUnit->GetCP();
                fpC1 = ptToUnit * ptVec1;
                fpC2 = ptToUnit * ptVec2;
                if (fpC1 > 0.1f && fpC1 < 0.9f && fpC2 > -0.3f && fpC2 < 0.3f)
                    return false;
            }
        }
    }
    else
    {
        if (lpUnit->CheckFlag(UNIT_FEEBLED))
            return false;
    }
    SUCTraceInfo info;
    if (NeedReliefTrace(cmd, info))
    {
        SetReliefTraceDest(info, ptTarget);
        if (!CheckRelief(info, lpUnit->GetCP()))
            return false;
    }
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// отличается от простого CreateAttackPlan тем, что не возвращает результат и фиксирует
// цель на одном месте
bool CUnitServer::CreateTestAttackPlan(const SUnitBasicCmd &cmd, bool testPosition)
{
    CorePerf::AiTimer timing(CorePerf::AiTestPlan);
    SL1Command tmp;
    CMapObject *pTarget = cmd.pTarget;
    if (pTarget && pTarget->WhoAmI() == HPC_UNIT)
        pTarget->SetFlag(UNIT_GETFUTUREPOS);
    bool bRv = CreateAttackPlan(cmd, tmp, testPosition);
    if (pTarget && pTarget->WhoAmI() == HPC_UNIT)
        pTarget->ResetFlag(UNIT_GETFUTUREPOS);
    return bRv;
}
/////////////////////////////////////////////////////////////////////////////////////
// а не лутит ли уже кто pTarget?
bool CUnitServer::IsLootLocked(CMapObject *pTarget)
{
    if (pTarget->CheckFlag(UNIT_LOOT_LOCKED))
        return true;

    CMapObjectPtrList &list = *logic.environment.GetUnitsList();
    for (POSITION pos = list.GetHeadPosition(); pos;)
    {
        CUnit *pUnit = (CUnit *)list.GetNext(pos);
        if (!pUnit || pUnit->IsDead())
            continue;
        CUnitServer *pUS = (CUnitServer *)pUnit->GetUnitSpecific();
        if (pUS->curCommand.IsLoot() && pUS->curCommand.pTarget == pTarget &&
            (pUS->L1IsAttacking() || pUS->bLcChangingPoseToAttack))
            return true;
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
// проверить, достаем ли мы цель по высоте
bool CUnitServer::IsTargetReachable(const SUnitBasicCmd &cmd)
{
    if (cmd.cmd != UC_ATTACK && cmd.cmd != UC_SKILL)
        return true;
    CUnit *pTarget = (CUnit *)cmd.pTarget;
    if (!pTarget || pTarget->WhoAmI() != HPC_UNIT)
        return true;
    if (pTarget->IsDead())
        return true;
    if(lpUnit->GetUserUnitStats()->cLocomotion==3||pTarget->GetUserUnitStats()->cLocomotion==3) {
        if(cmd.cmd==UC_ATTACK&&IsCurrentWeaponABow())return true;
        const auto a=lpUnit->GetCP(),b=pTarget->GetCP();
        return std::abs(lpUnit->CalcZ(a.x,a.y)-pTarget->CalcZ(b.x,b.y))<1.5f;
    }
    if (pTarget->GetAIClass() != 0)
        return true;
    // now we have to check heights
    if (cmd.cmd == UC_ATTACK && IsCurrentWeaponABow())
        return true;
    return pTarget->GetPrototype()->fAltitude + pTarget->GetCP().z < 1.5f;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::CanAttack(const SUnitBasicCmd &cmd)
{
    if (!IsTargetReachable(cmd))
        return false;
    return CreateTestAttackPlan(cmd);
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::CanAttackFrom(const SUnitBasicCmd &cmd, const CPlot3D &ptPos)
{
    if (!IsTargetReachable(cmd))
        return false;
    CPlot3D prevCP = lpUnit->GetCP();

    lpUnit->cp = ptPos;
    // This is a hypothetical route endpoint, not a physical placement.
    // FindAttackPath may probe the target centre while its body is on the map.
    bool bRv = CreateTestAttackPlan(cmd, true);
    lpUnit->cp = prevCP;
    return bRv;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! Attack planning system
/////////////////////////////////////////////////////////////////////////////////////
// Existing overlaps (including loaded ones) must clear before melee can stop
// movement and leave both bodies standing inside one another. The target alone
// may overlap a little: it grew by a spell or the attacker stood up. Clearing
// that turned the hero's back on the enemy for a step of 15 cm.
// С этого места бить нельзя: оно занято своим, обещано крупному или боец зашёл в саму цель.
bool CUnitServer::MustLeavePlace(CUnit *target)
{
    auto &world = *(CWorldServer *)GetWorld();
    if (unsigned(world.GetSegmentTimeCounter()) < standAnyway)
        return false;
    auto &nav = world.aiMap.Navigation();
    const float distance = sqrtf(distanceXY2(lpUnit->GetCP(), target->GetCP()));
    SUnitBasicCmd cmd;
    cmd.MakeAttack(target);
    const float reach = GetHitDist(cmd);
    if (distance > reach)
        return false;
    return !MeleeOverlap::CanStay(distance, nav.CollisionRadius(lpUnit) + nav.CollisionRadius(target)) ||
           !nav.ClaimPlace(lpUnit, target, reach);
}
/////////////////////////////////////////////////////////////////////////////////////
// function to create attack plans return TRUE if attack plan creation succeded
// attack should be made from point unit standing on
// calcs attackInfo
bool CUnitServer::CreateAttackPlan(const SUnitBasicCmd &atk, SL1Command &cmd, bool testPosition)
{
    int nHit;
    SL0AnimationSeq animation;
    CPlot3D unitPos = lpUnit->GetCP(), unitOrientation;
    int nCurSegment = GetWorldBase()->GetSegmentTimeCounter();
    float fpRotationSpeed, fpOriginalAngle, fpTargetAngle, fpAngle, fpMoveSpeed;
    float fpDist, fpPrevDist, fpHitDist, fpHitDistRun;
    int nRotationTimeMax;
    CSpell *pSpell = 0;

    if (!testPosition && atk.IsAttack() && !atk.HasPointOfUse() && !HasRangedAttack() && GetCurrentWeaponType() != RPGWST_MAGIC &&
        !atk.pTarget.IsEmpty() && atk.pTarget->WhoAmI() == HPC_UNIT &&
        MustLeavePlace((CUnit *)(CMapObject *)atk.pTarget))
        return false;
    // check if we arrived to use point, if one is specified
    if (atk.HasPointOfUse())
    {
        if (distanceXY2(atk.ptTarget, lpUnit->GetCP()) > sqr(GetHitDist(atk)))
            return false;
    }
    cmd.Clear();
    // choose animation
    switch (atk.cmd)
    {
    case UC_ATTACK:
        CalcAttackDirection(cmd, animation, nHit, atk.pTarget);
        break;
    case UC_CASTPOINT:
    case UC_CASTUNIT: {
        pSpell = GetSpell(atk);
        auto*mod=ModRuntime::Current();ModSkills::Config config;
        if(atk.cmd==UC_CASTPOINT&&mod&&mod->PointSkill(pSpell)&&mod->SkillConfig(pSpell,config)){cmd.eAttackLocation=RPGHL_BODY;GetAttackAnimation(animation,nHit,UC_ATTACK,ADB_MODIFIER_HDIRECTION1_MIDDLE|ADB_MODIFIER_VDIRECTION1_MIDDLE);}
        else GetCastAnimation(animation, nHit, atk.cmd, GetSpellCastTime(pSpell, atk.nQSpellNum), CastSpeed(pSpell));
    }
    break;
    default:
        GetAttackAnimation(animation, nHit, atk.cmd, atk.nQSpellNum);
        break;
    }
    if (nHit <= 0)
    {
#ifdef _DEBUG
        CString szTemp;
        szTemp.Format("Attack has zero nHit\n");
        OutputDebugString(szTemp);
#endif
        nHit = 1;
    }
    // Only the two target predictions use the ASI's fixed hit offset.
    const CModPackage *predictionMod = ModRuntime::Current();
    const int nPredictionHit = predictionMod && predictionMod->SpellAddon().Feature28() == 1
                                   ? 5 : nHit;
    // calc distance from which hit is possible
    fpHitDist = GetHitDist(atk);
    if (atk.HasPointOfUse())
        fpHitDist = 1e10f;
    // determine start orientation and acquire some rotation parameters
    unitOrientation = -lpUnit->GetYAxis();
    fpOriginalAngle = float(atan2(unitOrientation.y, unitOrientation.x));
    lpUnit->GetSpeeds(fpMoveSpeed, fpRotationSpeed);
    nRotationTimeMax = Float2Int(FP_PI / fpRotationSpeed) + 3;

    // по убегающему юниту расстояние больше, эквивалентно атаке из бега
    bool bPredictTargetPos = false;
    int nPredictShift = 0;
    CUnit *pTargetUnit = 0;
    CPlot3D ptTargetDestPos = atk.GetTargetCP(); // положение цели
    CPlot3D ptDir = ptTargetDestPos - unitPos;   // направление на цель
    float fpStartDist2 = distanceXY2(unitPos, ptTargetDestPos);
    float fpTargetMove = 0;
    if (!atk.pTarget.IsEmpty() && atk.pTarget->WhoAmI() == HPC_UNIT)
        pTargetUnit = (CUnit *)atk.pTarget;
    if (pTargetUnit)
    {
        fpTargetMove = atk.GetTargetSpeed();
        // если юнит находится в пределах досягаемости в начале атаки, то атака возможна
        // и ее расстояние учитывает перемещение
        if (fpStartDist2 <= sqr(fpHitDist) && (unitOrientation * ptDir) > 0.5f * sqrt(fpStartDist2))
        {
            fpHitDistRun = sqr(fpHitDist +
                               (nPredictionHit + nRotationTimeMax / 2) * AITile2Meter(fpTargetMove) + 0.5f);
        }
        else
        {
            // в обычной ситуации атака производится по юниту на расстоянии атаки
            fpHitDistRun = sqr(fpHitDist + 0.5f);
            if (pTargetUnit->IsMoving())
                bPredictTargetPos = true;
        }
        if (atk.IsCast() && !atk.HasPointOfUse() && pTargetUnit->IsMoving())
        {
            bPredictTargetPos = true;
            float fpSpeed;
            CSpell *pSpell = GetSpell(atk);
            if (pSpell && pSpell->IsOnTile() && (fpSpeed = pSpell->GetSpeed()) > 0)
                nPredictShift = static_cast<int>(15 * sqrt(fpStartDist2) / fpSpeed - 3);
        }
    }
    else
    {
        fpHitDistRun = sqr(fpHitDist);
    }
    cmd.fpHitDist2 = fpHitDistRun; // допустимое расстояние атаки

    // test attack possibility in i segments
    fpHitDist = sqr(fpHitDist); // square distance beforehand to avoid multiple sqrt
    fpPrevDist = 1e30f;

    for (int i = 0; i < nRotationTimeMax; i++, fpPrevDist = fpDist)
    {
        if (bPredictTargetPos)
        {
            ptTargetDestPos = pTargetUnit->GetFuturePosition(nCurSegment + i + nPredictionHit +
                                                             nPredictShift);
            ptDir = ptTargetDestPos - unitPos;
        }
        // check if distance is ok to hit
        fpDist = ptDir.x * ptDir.x + ptDir.y * ptDir.y;
        if (fpDist > fpHitDist)
        {
            if (fpDist <= fpPrevDist)
                continue;
            // если цель удаляется
            if (fpDist > fpPrevDist)
            {
                // цель слишком далеко - дальше проверять бесполезно
                if (fpDist >= fpHitDistRun)
                    return FALSE;
            }
        }
        // check time to rotate is enough
        if (ptDir.x == 0 && ptDir.y == 0)
            fpAngle = 0;
        else
        {
            if (pTargetUnit && pTargetUnit->GetID() ==
                                   lpUnit->GetID()) // не надо поворачиваться, чтобы атаковать себя
                fpAngle = 0;
            else
            {
                fpTargetAngle = float(atan2(ptDir.y, ptDir.x));
                fpAngle = fabs(fpTargetAngle - fpOriginalAngle);
                if (fpAngle > FP_PI)
                    fpAngle = 2 * FP_PI - fpAngle;
                if (fpAngle > 0.01f && int(fpAngle / fpRotationSpeed) + 1 > i)
                    continue;
            }
        }
        // all tests are ok, create attack plan
        if (!AttackIsDirect(atk, ptTargetDestPos, nCurSegment + i + nHit))
            return false;
        // fill rest of cmd
        cmd.nTargetID = atk.GetTargetID();
        cmd.nTimeStrikeMoment = nCurSegment + i;
        cmd.nHitTime = cmd.nTimeStrikeMoment + nHit;
        cmd.attackAnimation = animation;
        cmd.bCalledShot = ERPGHitLocations(atk.nQSpellNum) != RPGHL_ALL;
        cmd.ptDir = ptDir;
        if (atk.IsCast())
        {
            ASSERT(pSpell);
            cmd.bCast = true;
            if (pSpell)
            {
                if (pSpell->IsOnTile())
                    cmd.nTargetID = -1;
                auto *animationMod = ModRuntime::Current();
                if (animationMod && animationMod->CombatSetting("LoadSpellAnimationFromSlotsField"))
                    cmd.castType = static_cast<ERPGMagicSubtypes>(pSpell->GetPrototype()->dwSlots);
                else switch (pSpell->GetSubtypeID() >> 16)
                {
                case SPELL_ID_RICKMAGIC:
                    cmd.castType = RPGMST_LIGHTNING;
                    break;
                case SPELL_ID_CURSEMAGIC:
                    cmd.castType = RPGMST_FIRE;
                    break;
                default:
                    cmd.castType = pSpell->GetMagicSubtype();
                    break;
                }
            }
            else
                cmd.castType = RPGMST_UNKNOWN;
        }
        return true;
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
// move to target during attack - rather difficult function for ranged attacks :)
// failures to move to target currently are untracked
void CUnitServer::LogChaseStop(const char* reason)
{
    if (RuntimeDiagnostics::Enabled() && !L1IsMoving() && !curCommand.pTarget.IsEmpty())
        GameJournal::Event("NAV","chase_stop","unit=%d target=%d reason=%s",
                           lpUnit->GetID(),curCommand.pTarget->GetID(),reason);
}

void CUnitServer::CheckChaseRecovery()
{
    CMapObject* target=curCommand.pTarget;
    if (!curCommand.IsAttack() || !target || target->IsDead() || !target->IsMoving() ||
        target->WhoAmI()!=HPC_UNIT || bL1PlayingSuffer || lpUnit->CheckFlag(UNIT_STUN)) return;
    if (eL1State==UL1_SPECIAL && !animCallback)
    {
        const auto next=target->GetFuturePosition(GetWorldBase()->GetSegmentTimeCounter()+1);
        if (Navigation::ResumeChase(meleeRecoveryTarget==target->GetID(),target->IsMoving(),distanceXY2(target->GetCP(),lpUnit->GetCP()),
                                    distanceXY2(next,lpUnit->GetCP()),sqr(GetHitDist(curCommand))))
        {
            L1SetPhase(UL1_NONE);
            return;
        }
    }
    LogChaseStop("animation");
}

bool CUnitServer::InMeleeReach(CUnit *target)
{
    SUnitBasicCmd cmd;
    cmd.MakeAttack(target);
    return IsTargetReachable(cmd) && distanceXY2(target->GetCP(), lpUnit->GetCP()) <= sqr(GetHitDist(cmd));
}

// Есть ли у цели место и просвет между врагами, чтобы к нему пройти.
bool CUnitServer::ApproachOpen(CUnit *target)
{
    if (InMeleeReach(target))
        return true;
    auto &nav = ((CWorldServer *)GetWorld())->aiMap.Navigation();
    SUnitBasicCmd cmd;
    cmd.MakeAttack(target);
    Navigation::Location place;
    return IsTargetReachable(cmd) &&
           nav.TakePlace(lpUnit, target, GetHitDist(cmd), place, true) == NavigationWorld::PlaceKind::Front &&
           nav.WayOut(lpUnit, place.position);
}
bool CUnitServer::CrowdedOut(CUnit *target)
{
    if (crowdedTarget != target->GetID())
        return false;
    const auto now = unsigned(GetWorldBase()->GetSegmentTimeCounter());
    if (now < crowdedCheck)
        return true;
    crowdedCheck = now + 10;
    if (!ApproachOpen(target))
        return true;
    crowdedTarget = -1;
    return false;
}
// Цель движется, а удар ещё не готов: успеем догнать, можно постоять.
bool CUnitServer::RestsBeforeHit(CMapObject *pTarget, float fpHitDist, bool bBody)
{
    const int now = GetWorldBase()->GetSegmentTimeCounter();
    const int left = nCanAttackTime + N_MAXIMUM_HIT_FRAME - now;
    const float speed = AITile2Meter(lpUnit->GetSpeed());
    if (left <= 0 || speed <= 0)
        return false;
    const auto from = lpUnit->GetCP();
    if (fabs(pTarget->GetFuturePosition(left + now) - from) - fpHitDist >= left * speed)
        return false;
    // Отряд на краю досягаемости держит бег, враги ведут погоню как раньше.
    return !bBody || Navigation::CanSettleInChase(L1IsIdle() || !lpUnit->GetOwner(),
        distanceXY2(pTarget->GetTargetCP(), from), distanceXY2(pTarget->GetFuturePosition(now + 1), from),
        distanceXY2(pTarget->GetFuturePosition(now + Navigation::ChaseRestTicks), from), sqr(fpHitDist));
}
// Стрелок и маг не стоят внутри своего, отходят на ближайшее свободное место.
bool CUnitServer::StepAside()
{
    if (stepAside && L1IsMoving())
        return true;
    auto &world = *(CWorldServer *)GetWorld();
    auto &nav = world.aiMap.Navigation();
    const auto now = unsigned(world.GetSegmentTimeCounter());
    if (L1IsMoving() || now < nextApproach)
        return false;
    nextApproach = now + 15 + lpUnit->GetID() % 4;
    Navigation::Location place;
    if (!nav.StandsInside(lpUnit) || !nav.FreeNear(lpUnit, nav.Position(lpUnit, world.aiMap), 3.f, place) ||
        !L1StartMove(CPlot3D(place.position.x, place.position.y, 0), 5.f, &place) || !L1IsMoving())
    {
        bL1MovementFailed = false;
        return false;
    }
    stepAside = true;
    return true;
}
// До выбранного места не дойти. Несколько неудач подряд отменяют удар, и боец выбирает другую цель.
void CUnitServer::ApproachFailed()
{
    auto &world = *(CWorldServer *)GetWorld();
    world.aiMap.Navigation().RejectPlace(lpUnit);
    const auto now = unsigned(world.GetSegmentTimeCounter());
    approachFailed = now;
    nextApproach = now + 4;
    if (!curCommand.pTarget.IsEmpty())
    {
        blockedApproach = crowdedTarget = curCommand.pTarget->GetID();
        crowdedCheck = now + 10;
    }
    if (++approachFails >= 4)
    {
        approachFails = 0;
        LogChaseStop("no_path");
        if (!curCommand.pTarget.IsEmpty())
        {
            auto &nav = world.aiMap.Navigation();
            const auto cp = curCommand.pTarget->GetCP();
            const float reach = GetHitDist(curCommand);
            GameJournal::Event("NAV", "attack_failed", "unit=%d target=%d reach=%.3f %s", lpUnit->GetID(), blockedApproach, reach, nav.Whereabouts(lpUnit).c_str());
            nav.ExplainRefusal(lpUnit, nav.Position(lpUnit, world.aiMap), {cp.x, cp.y, world.aiMap.GetTileHeight(cp)}, reach, "no_place");
        }
        L1StopMovement(true);
        return;
    }
    bL1MovementFailed = false;
    if (!L1IsIdle())
        L1StartIdle();
}
int CUnitServer::ChasedTarget() const
{
    return chasesBehind && curCommand.IsAttack() && !curCommand.pTarget.IsEmpty() ? curCommand.pTarget->GetID() : -1;
}
// Ближний бой: занять место у цели и бить, а если мест нет, ждать вторым рядом.
void CUnitServer::ApproachBody(CUnit *pTarget)
{
    auto &world = *(CWorldServer *)GetWorld();
    auto &nav = world.aiMap.Navigation();
    const auto now = unsigned(world.GetSegmentTimeCounter());
    const auto from = lpUnit->GetCP(), at = pTarget->GetCP();
    const float reach = GetHitDist(curCommand), distance = sqrtf(distanceXY2(from, at));
    if (approachTarget != pTarget->GetID())
    {
        approachTarget = pTarget->GetID();
        approachFails = 0;
        nextApproach = standAnyway = 0;
        blockedApproach = -1;
        nav.LeavePlace(lpUnit->GetID());
    }
    else if (approachFails && now - approachFailed > 90)
        approachFails = 0;

    const bool leave = MustLeavePlace(pTarget);
    // Быстрые враги обгоняют бегущего и встают у него на дороге: Navigation/Pinning.h.
    const auto willBe = [&](int ticks) {
        const auto there = pTarget->GetFuturePosition(int(now) + ticks);
        return Navigation::Point{there.x, there.y, there.z};
    };
    const float touch = nav.CollisionRadius(lpUnit) + nav.CollisionRadius(pTarget);
    int side = 0;
    Navigation::Runner runner;
    if (pTarget->IsMoving())
    {
        runner = Navigation::Running({at.x, at.y, at.z}, willBe(10), 10);
        side = nav.Overtakes(lpUnit, pTarget, runner, touch);
    }
    const Navigation::Point here{from.x, from.y, from.z};
    if (!leave && (pTarget->IsMoving() ? (side ? Navigation::BlocksWay(runner, here, touch) : RestsBeforeHit(pTarget, reach, true))
                                       : distance <= reach && AttackIsDirect(curCommand, pTarget->GetTargetCP(), int(now))))
    {
        if (distance <= reach)
        {
            blockedApproach = -1;
            approachFails = 0;
        }
        L1StartIdle();
        LogChaseStop("rest");
        return;
    }
    // Место выбирается несколько раз в секунду, а не на каждом шаге игры.
    if (now < nextApproach && !(pTarget->IsMoving() && L1IsFree()))
    {
        if (L1IsFree())
            L1StartIdle();
        return;
    }
    Navigation::Location place;
    const auto kind = nav.TakePlace(lpUnit, pTarget, reach, place);
    const bool front = kind == NavigationWorld::PlaceKind::Front;
    nextApproach = now + (front ? 8 : 15) + lpUnit->GetID() % 3;
    if (kind == NavigationWorld::PlaceKind::None)
    {
        blockedApproach = pTarget->GetID();
        if (distance > reach)
        {
            ApproachFailed();
            return;
        }
        // Отойти некуда: бить отсюда.
        standAnyway = now + 30;
        L1StartIdle();
        return;
    }
    blockedApproach = front ? -1 : pTarget->GetID();
    if (!front)
    {
        crowdedTarget = pTarget->GetID();
        crowdedCheck = now + 10;
    }
    else if (crowdedTarget == pTarget->GetID())
        crowdedTarget = -1;
    chasesBehind = false;
    if (side)
    {
        const auto goal = Navigation::OvertakeGoal(here, AITile2Meter(lpUnit->GetSpeed()), side, runner, touch, willBe);
        Navigation::Location ahead;
        if (front && nav.AccessibleAhead(lpUnit, place.position, goal, ahead))
            place = ahead;
        else
        {
            nav.StopOvertaking(lpUnit, pTarget);
            side = 0;
        }
    }
    // К бегущей цели идём туда, где её место будет.
    if (pTarget->IsMoving() && !side)
    {
        // Скорость по её маршруту, а не по взгляду: отступать можно и спиной вперёд.
        constexpr int sample = 10;
        const auto shift = pTarget->GetFuturePosition(int(now) + sample) - at;
        const float away = distance > .01f ? (shift.x * (at.x - from.x) + shift.y * (at.y - from.y)) / (distance * sample) : 0;
        const int ahead = Navigation::ChaseLead(distance - reach, AITile2Meter(lpUnit->GetSpeed()), away);
        const auto future = pTarget->GetFuturePosition(int(now) + ahead);
        Navigation::Location shifted;
        if (nav.AccessibleAhead(lpUnit, place.position, {place.position.x + future.x - at.x, place.position.y + future.y - at.y, 0}, shifted))
            place = shifted;
        // Место с нашей стороны: бежим следом. Место с другой стороны: цель надо обогнать.
        chasesBehind = (place.position.x - future.x) * (from.x - at.x) + (place.position.y - future.y) * (from.y - at.y) > 0;
    }
    const float left = std::hypot(place.position.x - from.x, place.position.y - from.y);
    const auto arrival = Navigation::Arrived(front, pTarget->IsMoving() != FALSE, left, distance, reach);
    if (arrival == Navigation::Arrival::Useless)
    {
        GameJournal::Event("NAV", "place_short", "unit=%d target=%d distance=%.3f reach=%.3f", lpUnit->GetID(), pTarget->GetID(), distance, reach);
        ApproachFailed();
        return;
    }
    if (arrival == Navigation::Arrival::Here)
    {
        if (distance <= reach)
            standAnyway = now + 30;
        // Второй ряд отдыхает лицом к цели.
        const CPlot3D look(at.x - from.x, at.y - from.y, 0);
        const auto facing = -lpUnit->GetYAxis();
        if (distance > .01f && (look.x * facing.x + look.y * facing.y) / distance < .8f)
            L1StartRotate(look, 0);
        else
            L1StartIdle();
        return;
    }
    if (L1IsMoving() && std::hypot(place.position.x - path.ptDestination.x, place.position.y - path.ptDestination.y) < (front && !pTarget->IsMoving() ? .03f : .1f) + left * .1f)
        return;
    if (L1StartMove(CPlot3D(place.position.x, place.position.y, 0), lpUnit->GetMaxAttackPathLength(distance) + (side ? 10 : 5), &place))
        return;
    if (!side)
    {
        ApproachFailed();
        return;
    }
    // Обогнать здесь негде: на следующем решении бежит следом, как все.
    nav.StopOvertaking(lpUnit, pTarget);
    nextApproach = now;
    bL1MovementFailed = false;
    if (!L1IsIdle())
        L1StartIdle();
}

void CUnitServer::MoveToTarget()
{
    CorePerf::Timer timing(CorePerf::CombatApproach);
    CPlot3D ptDest;
    float fpHitDist;
    CWorldServer *pWS = (CWorldServer *)GetWorldBase();
    int nCurSegment = pWS->GetSegmentTimeCounter(), nForwardTime;

    // Preserve a terminal failure until ExecAttack hands it to the AI.
    if(L1IsMoveFailed())return;
    lpUnit->bNeedFastPath = TRUE;
    // if we need to move to the point of use or point of cast destination
    if (curCommand.HasPointOfUse() || curCommand.pTarget.IsEmpty())
    {
        ptDest = curCommand.ptTarget;
        if (L1IsMoving() && distanceXY2(ptDest, path.ptDestination) <= sqr(0.3f))
            return;
        bool bFound = L1StartMove(ptDest);
        if (bFound)
        {
            // а туда ли путь-то нашли? :)
            // A pending search has no endpoint yet, it is not a refusal.
            if (!(path.navigationPending && curCommand.IsScience()) && distanceXY2(path.GetFinalPoint(), ptDest) > sqr(0.3f))
            {
                if (!CanAttackFrom(curCommand, path.GetFinalPoint()))
                    bFound = false;
            }
        }
        if (!bFound)
        {
            InformAttackPathNotFound(curCommand);
            LcCancelCommand();
            bLcCommandFail = true;
        }
        return;
    }
    // more conventional path - we have some target and move to it
    CMapObject *pTarget = curCommand.pTarget;
    const bool bodyMelee = curCommand.IsAttack() && pTarget->WhoAmI() == HPC_UNIT &&
                           HasBodyMeleeAttack();
    if (bodyMelee)
    {
        ApproachBody((CUnit *)pTarget);
        return;
    }
    fpHitDist = GetHitDist(curCommand);
    if (StepAside())
        return;
    CPlot3D ptTargetPos = pTarget->GetTargetCP();
    if (!pTarget->IsMoving() && distanceXY2(ptTargetPos, lpUnit->GetCP()) <= sqr(fpHitDist) &&
        AttackIsDirect(curCommand, ptTargetPos, nCurSegment))
    {
        L1StartIdle();
        return;
    }
    // проверим, надо ли бежать за движущейсся целью или мы и так успеем и можно отдохнуть
    if (pTarget->IsMoving() && RestsBeforeHit(pTarget, fpHitDist, false))
    {
        L1StartIdle();
        return;
    }
    // move to target
    if (L1IsFree() || L1IsIdle() || nMoveToTargetTime - nCurSegment < 16)
    {
        float fpTargetDist = fabs(pTarget->GetTargetCP() - lpUnit->GetCP());
        float fpMaxSpeed = lpUnit->GetSpeed();
        if (pTarget->IsMoving())
        {
            CPlot3D ptDir = pTarget->GetCP() - lpUnit->GetCP();
            float fpDirLeng = fabs(ptDir);
            if (fpDirLeng > 0)
                ptDir /= fpDirLeng;
            fpMaxSpeed += pTarget->GetSpeed() * (ptDir * pTarget->GetYAxis());
        }
        fpMaxSpeed = Max(0.1f, fpMaxSpeed);
        nForwardTime = Min(64, Float2Int((fpTargetDist - fpHitDist) / fpMaxSpeed)); // 0.1f ) );
        nForwardTime = Max(2, nForwardTime);
        ptDest = pTarget->GetFuturePosition(nCurSegment + nForwardTime);
        if (L1IsMoving() &&
            distanceXY2(ptDest, path.ptDestination) < sqr(0.1f + fpTargetDist * 0.1f)) 
        {
            // set maximal path length
            path.ptDestination.z = lpUnit->GetMaxAttackPathLength(fpTargetDist) + 5;
            return;
        }
        // если это юнит под управлением ai, то в атаку в обход он не пойдет
        float fpMaxPathLength = lpUnit->GetMaxAttackPathLength(fpTargetDist) + 5;
        // если до цели дойти нельзя, то облом
        bool bGraphRebuild = theWorldServer.aiMap.SetGraphRebuild(false);
        if (distanceXY2(lpUnit->cp, ptDest) > 0.1f)
        {
            CPlot3D ptPathDest(lpUnit->GetCP() * 0.001f + ptDest * 0.999f);
            ptPathDest.z = ptDest.z;
            theWorldServer.aiMap.RemoveObject(pTarget);
            if (!L1StartMove(ptPathDest, fpMaxPathLength))
            {
                LogChaseStop("no_path");
                L1SetMoveFailed();
            }
            theWorldServer.aiMap.AddObject(pTarget);
            theWorldServer.aiMap.SetGraphRebuild(bGraphRebuild);
            // если к цели нельзя подойти достаточно близко, то облом
            if (!path.navigationPending && distanceXY2(ptDest, path.GetFinalPoint()) > sqr(fpHitDist))
                L1StopMovement(true); //( L1SetMoveFailed();
            nMoveToTargetTime = nCurSegment + nForwardTime;
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::StartAttack()
{
    CPlot3D ptFuture;
    int nCurSegment = GetWorldBase()->GetSegmentTimeCounter();
    bLcChangingPoseToAttack = false;
    if (nCanAttackTime > nCurSegment && curCommand.IsAttack())
    {
        MoveToTarget(); // including ResetAttackPlan();
        return;
    }
    // allow weapon change in case of attacking without pauses
    if (auto* mod=ModRuntime::Current();mod && mod->CombatSetting("JMVAttacks")) {
        if (ModEquipmentSwitch::BeforeAttack(ModEquipmentSwitch::RuntimeCache(),int(lpUnit->GetID()),
                lpUnit->dwCurrentWeapon,lpUnit->dwWishWeapon,true,mod->CombatSetting("JMVNoWeaponSwitchShit")!=0))
            lpUnit->ChangeWeapon(lpUnit->dwWishWeapon);
    } else L1ChangeWeapon();
    if (CreateAttackPlan(curCommand, level1Command))
    {
        // если кто-то уже начал лутить этого товарища, то мы не успели
        if (curCommand.IsLoot() && IsLootLocked(curCommand.pTarget))
        {
            LcCancelCommand();
            return;
        }
        // примем позу, удобную для выбранного действия
        bool bNeedPose = false;
        if (curCommand.IsSkill())
        {
        }
        else if (curCommand.IsCast() && lpUnit->GetTypeID() == MOTID_HUMAN)
        {
            if (currentPose.pose == UP_LAY)
            {
                LowNewWishPose(UP_CRAWL);
                bNeedPose = true;
            }
        }
        else
        {
            if (currentPose.pose != UP_STAND)
            {
                LowNewWishPose(UP_STAND);
                bNeedPose = true;
            }
        }
        //
        LcConvertPoses();
        if (!LcChangePose())
        {
            if (bNeedPose)
            {
                bLcCommandFail = true;
                LcCancelCommand();
                return;
            }
        }
        else
        {
            bLcChangingPoseToAttack = true;
            return;
        }
        // а доступна ли цель для текущего оружия
        if (!IsTargetReachable(curCommand))
        {
            InformFailure(ACK_HERO_REFUSE_TARGET_TOO_HIGH);
            LcCancelCommand();
            return;
        }
        // последние проверки перед атакой
        if (nCanAttackTime > level1Command.nTimeStrikeMoment && curCommand.IsAttack())
            MoveToTarget(); // including ResetAttackPlan();
        else
        {
            // calc delay to next attack
            if (curCommand.IsAttack())
            {
                int nAttackCycle = GetAttackCycleTime(curCommand.cmd, lpUnit->GetCurrentQWeapon());
                // «Лови момент» и «Кровавый раж»; удар начался, готовность потрачена
                nAttackCycle = int(nAttackCycle / talents.AttackSpeed(NewCombat::Current(), nCurSegment, true));
                nCanAttackTime = Max(nCanAttackTime, nCurSegment + nAttackCycle);
            }
            if (curCommand.IsCast() && !IsCastPossible(curCommand))
            {
                if ((curCommand.nQSpellNum & 0x80000000) == 0)
                    InformFailure(ACK_HERO_REFUSE_CANT_CAST);
                else
                    InformFailure(ACK_HERO_REFUSE_SCIENCE_FAILED);
                bLcCommandFail = true;
                LcCancelCommand();
                return;
            }
            // determine if we need to predict target position
            bool bPredictTarget = true;
            if (!curCommand.pTarget.IsEmpty() && curCommand.pTarget->WhoAmI() == HPC_UNIT)
            {
                CUnit *pTarget = (CUnit *)curCommand.pTarget;
                CUnitServer *pUS = (CUnitServer *)pTarget->GetUnitSpecific();
                if (((CUnit *)pUS->curCommand.pTarget) == lpUnit)
                    bPredictTarget = false;
            }
            // start attack itself
            blockedApproach=-1;
            BYTE nSoundSet = 0;
            if (curCommand.cmd == UC_ATTACK)
            {
                CUnit *pTarget = (CUnit *)curCommand.pTarget;
                if (pTarget->WhoAmI() == HPC_UNIT)
                {
                    CUnitServer *pUS = (CUnitServer *)pTarget->GetUnitSpecific();
                    // Native JMV attack start is a no-op; its original DetermineHit wrapper returns false.
                    // Build the real portion only at the impact frame, avoiding an early RNG/critical owner.
                    if (UsesNativeAttackPhase(curCommand) ||
                        UsesNativeOrdinaryImpact(lpUnit, curCommand, level1Command.attackAnimation)) nSoundSet = 1;
                    else {
                        UseAttackStart(curCommand.pTarget, level1Command.eAttackLocation,
                                       level1Command.bCalledShot);
                        if (ModSkills::Slot(curCommand.dwParam)<0 && !pUS->DetermineHit(&level1AP, GetUnit()))
                            nSoundSet = 1;
                    }
                }
            }
            L1StartAttack(bPredictTarget, nSoundSet);
            if (curCommand.IsCast())
            {
                talents.BeginReading();
                CombatFeed::ReadingStarted(lpUnit, curCommand.pTarget, GetSpell(curCommand), level1Command.nHitTime - nCurSegment, reading);
            }
            TraceMeleeReach(0, curCommand.pTarget);
        }
    }
    else
    {
        // атака не удалась - сообщим об этом
        MoveToTarget();
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// выполнить атаку, включая подход на расстояние атаки
void CUnitServer::ExecAttack()
{
    CPlayer *pPlayer;
    bool bTargetVisible = true;
    pPlayer = lpUnit->GetOwner();
    // check if command is canceled due to out of sight
    CUnit *pTarget = (CUnit *)curCommand.pTarget;
    if (pPlayer && pTarget && pTarget->WhoAmI() == HPC_UNIT)
    {
        if (!logic.environment.IsUnitVisible(lpUnit, pTarget))
            bTargetVisible = ((CPlayerServer *)pPlayer->GetPlayerSpecific())
                                 ->IsUnitVisibleToParty(pTarget);
    }
    // не пора ли прекратить выполнение команды по тем или иным причинам
    if (!LcTargetIsValid(curCommand) || L1IsMoveFailed() || !bTargetVisible)
    {
        if (L1IsMoveFailed())
        {
            bLcCommandFail = true;
            InformAttackPathNotFound(curCommand);
        }
        if (!bTargetVisible)
        {
            bLcCommandFail = true;
            InformFailure(ACK_HERO_REFUSE_CANT_SEE_TARGET);
        }
        LcCancelCommand();
        L1CancelAttack();
        return;
    }
    StartAttack();
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::CalcAttackDest(SUnitCommand &cmd, CAIFullRoute *pRes, bool *pPending)
{
    CWorldServer *pWS = (CWorldServer *)GetWorldBase();
    CMapObject *pTarget = cmd.pTarget;

    cmd.ptTarget.z = -1;
    if (cmd.cmd != UC_SKILL || cmd.pTarget.IsEmpty() || cmd.nQSpellNum != RPGMSKL_SCIENCE)
        return true;
    auto *lever = ModRuntime::Current() && pTarget->WhoAmI() == HPC_LEVER ? static_cast<CLeverObject *>(pTarget) : nullptr;
    if (lever)
    {
        cmd.bUsePoint = false;
        modLeverTarget = nullptr;
        modLeverId = 0;
        modLeverRing = false;
    }
    CArray<CPlot3D, CPlot3D &> points;
    pTarget->GetUsePoints(points, lpUnit->GetAttackDistance());
    if (points.IsEmpty())
    {
        if (!lever)
            return true;
        // Already close enough and standing: use the object from here.
        if (lever->UsesAuthoredInteraction() && !L1IsMoving() && CanAttack(cmd))
            return true;
    }

    // A long search may span several frames. The order is then accepted: movement owns the same
    // search and reports the refusal itself if the place turns out to be unreachable.
    int bestCost = 0x7fffffff;
    float bestDistance = 1e30f;
    bool found = false, pending = false, ring = false;
    CPlot3D bestPoint(0, 0, 0);
    const float tolerance = lever ? 0.5f : FP_MINIMAL_DISTANCE_TO_POU;
    auto consider = [&](CPlot3D place) {
        SAIPath route;
        if (!pWS->aiMap.NewPath(lpUnit, place, route))
            return;
        if (route.navigationPending)
        {
            Navigation::Location support;
            // Look at the height of the place itself: armour on a cliff is far above the hero.
            const auto &goal = route.navigationGoal.position;
            const float distance = distanceXY2(lpUnit->GetCP(), place);
            if (!lever || found || distance >= bestDistance ||
                !pWS->aiMap.Navigation().Accessible(lpUnit, {place.x, place.y, goal.z}, tolerance, support))
                return;
            pending = true;
            bestDistance = distance;
            bestPoint = place;
            return;
        }
        if (distanceXY2(route.GetFinalPoint(), place) >= sqr(tolerance) || route.nPathCost >= bestCost)
            return;
        found = true;
        pending = false;
        bestCost = route.nPathCost;
        bestPoint = place;
        if (pRes)
            route.GetWholeRoute(*pRes);
    };
    for (int i = 0; i < points.GetSize(); ++i)
        consider(points[i]);
    size_t places = 0;
    if (lever && !found && !pending)
    {
        ring = true;
        const auto around = pWS->aiMap.Navigation().UsePositions(lpUnit, lever, lpUnit->GetAttackDistance(), lever->FallbackReach(lpUnit));
        places = around.size();
        for (const auto &place : around)
        {
            consider(CPlot3D(place.position.x, place.position.y, lever->GetCP().z));
            if (found || pending)
                break;
        }
    }
    if (lever && lpUnit->IsHero())
        GameJournal::Event("NAV", "use_place", "unit=%d object=%d result=%s authored=%d ring=%d places=%zu at=(%.3f,%.3f) object_at=(%.3f,%.3f) reach=%.3f",
                           lpUnit->GetID(), lever->GetID(), found ? "found" : pending ? "pending" : "none", int(points.GetSize()), int(ring), places,
                           bestPoint.x, bestPoint.y, lever->GetCP().x, lever->GetCP().y, lever->FallbackReach(lpUnit));
    if (!found && !pending)
        return false;
    cmd.ptTarget = bestPoint;
    cmd.bUsePoint = true;
    if (lever)
    {
        modLeverTarget = lever;
        modLeverId = lever->GetRTID();
        modLeverPoint = bestPoint;
        modLeverRing = ring;
    }
    if (pPending)
        *pPending = pending;
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
float CUnitServer::CalcAttackPathLeng(const SUnitCommand &cmd, CAIFullRoute &move)
{
    if (!move.IsMoving())
        return 0;
    //
    CWorldServer *pWS = (CWorldServer *)GetWorldBase();
    bool bNeedTrace;
    CPlot3D ptTraceSrc, ptPrevPos, ptTarget, ptFrom;
    SUCTraceInfo trace;
    CRouteWalker walk;
    float fpTime, fpDist2;
    //
    walk.SetSpeeds(FP_SHOW_PATH_SPEED, 1e10f);
    walk.CreateWalkerRoute(move);
    bNeedTrace = NeedReliefTrace(cmd, trace);
    ptPrevPos = CPlot3D(0, 0, -1000);
    fpDist2 = sqr(GetHitDist(cmd));
    ptTarget = cmd.GetTargetCP();
    //
    for (fpTime = 0;; fpTime += 5)
    {
        CPlot3D vec;
        float fpSpeed;
        bool bRotate;
        int nTileX, nTileY;

        walk.GetPosition(0, move, fpTime + move.GetStartSegment(), bRotate, ptTraceSrc, vec,
                         fpSpeed, nTileX, nTileY);
        if (ptTraceSrc == ptPrevPos)
            break;
        ptPrevPos = ptTraceSrc;
        ptTraceSrc.x = AITile2Meter(ptTraceSrc.x);
        ptTraceSrc.y = AITile2Meter(ptTraceSrc.y);
        // расстояние
        if (distanceXY2(ptTraceSrc, ptTarget) > fpDist2)
            continue;
        if (!bNeedTrace)
            break;
        // террейн
        if (CheckRelief(trace, ptTraceSrc))
            break;
    }
    return fpTime;
}
/////////////////////////////////////////////////////////////////////////////////////
// найти точку использования, если нужно. Для юнитов игрока найти путь использования и
// показать его
bool CUnitServer::FindAttackPath(SUnitCommand &cmd, DWORD dwPositiveAck)
{
    bool bRv = true;
    CPlayer *pPlayer = lpUnit->GetOwner();
    if (cmd.cmd != UC_SKILL && !pPlayer)
        return true;
    float fpPathLeng = 1e6f;
    CAIFullRoute showPath;
    CPlayerServer *pPS = (CPlayerServer *)(lpUnit->GetOwner()->GetPlayerSpecific());
    CPlot3D ptTargetCP = cmd.GetTargetCP();

    bool pending = false;
    if (CalcAttackDest(cmd, &showPath, &pending))
    {
        if (!pPlayer)
            return true;
        if (CanAttack(cmd))
        {
            ShowFoundPath(showPath, ptTargetCP, CPlayer::PPT_NOPATH, CPlayer::PPR_OK);
            InformFailure(dwPositiveAck);
            return true;
        }
        // определим тип атаки
        CPlayer::EPathType type = CPlayer::PPT_USE;
        if (cmd.cmd == UC_ATTACK)
            type = CPlayer::PPT_ATTACK;
        if (cmd.IsCast())
        {
            CSpell *pSpell = GetSpell(curCommand.nQSpellNum);
            if (pSpell && pSpell->GetMagicSchool() == RPGMS_ELEMENTAL)
                type = CPlayer::PPT_ATTACK;
        }
        bool bCanAttack = false;
        CMapObject* victim=cmd.pTarget;
        const bool melee=cmd.cmd==UC_ATTACK && victim && victim->WhoAmI()==HPC_UNIT && HasBodyMeleeAttack();
        if (melee && !cmd.HasPointOfUse())
        {
            auto& map=theWorldServer.aiMap;
            auto& nav=map.Navigation();
            auto* target=static_cast<CUnit*>(victim);
            Navigation::Location place;
            // Место предварительное: к занятой цели боец всё равно пойдёт и встанет вторым рядом.
            if (nav.TakePlace(lpUnit,target,GetHitDist(cmd),place,true)==NavigationWorld::PlaceKind::Front)
            {
                SAIPath preview;
                const CPlot3D end(place.position.x,place.position.y,0);
                bCanAttack=LowFindPath(end,preview,TRUE,1.e6f,Navigation::GoalPolicy::Exact,&place);
                if (bCanAttack && !preview.navigationPending) preview.GetWholeRoute(showPath);
            }
            else bCanAttack=nav.Reachable(lpUnit,target,1.e6f,GetHitDist(cmd));
        }
        else
        if (!cmd.HasPointOfUse())
        {
            SAIPath pathFake;
            bool bGraphRebuild;
            CMapObject *pTarget = cmd.pTarget;
            // если путь найти не удалось, то все равно надо показать, что все Ok
            // потому что может быть можно атаковать с текущей позиции
            if (pTarget)
            {
                bGraphRebuild = theWorldServer.aiMap.SetGraphRebuild(false);
                theWorldServer.aiMap.RemoveObject(pTarget);
            }
            if (!LowFindPath(ptTargetCP, pathFake, TRUE))
                pathFake.CreateStand(lpUnit);
            //
            if (pTarget)
            {
                theWorldServer.aiMap.AddObject(pTarget);
                theWorldServer.aiMap.SetGraphRebuild(bGraphRebuild);
            }
            //
            pathFake.GetWholeRoute(showPath);
            bCanAttack = CanAttackFrom(cmd, showPath.GetFinalPoint());
            if (bCanAttack)
                fpPathLeng = CalcAttackPathLeng(cmd, showPath);
        }
        else
            bCanAttack = pending || CanAttackFrom(cmd, showPath.GetFinalPoint());
        // visualize found info
        CPlayer::EPathResult res = bCanAttack ? CPlayer::PPR_OK : CPlayer::PPR_FAILED;
        ShowFoundPath(showPath, ptTargetCP, type, res, fpPathLeng);
        bRv = bCanAttack;
    }
    else
    {
        ShowFoundPath(showPath, ptTargetCP, CPlayer::PPT_NOPATH, CPlayer::PPR_FAILED);
        bRv = false;
    }
    if (bRv)
        InformFailure(dwPositiveAck);
    else
        InformAttackPathNotFound(cmd);
    return bRv;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::ShowFoundPath(CAIFullRoute &move, const CPlot3D &ptDest, int pathType,
                                int pathResult, float fpShowLeng)
{
    CPlayer *pPlayer = lpUnit->GetOwner();
    if (!pPlayer)
        return;
    CPlayer::EPathType type = (CPlayer::EPathType)pathType;
    CPlayer::EPathResult res = (CPlayer::EPathResult)pathResult;
    CPlayerServer *pPS = (CPlayerServer *)pPlayer->GetPlayerSpecific();
    // show found path
    pPS->SendShowPath(lpUnit, move, ptDest, type, res, fpShowLeng);
    shownPath = {type == CPlayer::PPT_MOVE && move.IsMoving() && move.route.route.GetCount() >= 2,
                 ptDest.x, ptDest.y};
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::ShowFoundMovePath(SAIPath &move, bool bFound)
{
    if(move.navigationPending)return;
    if (logic.IsFollowing())
        return;
    CAIFullRoute full;
    if (!bFound)
    {
        ShowFoundPath(full, move.ptDestination, CPlayer::PPT_NOPATH, CPlayer::PPR_FAILED);
        if (!logic.GetPlayerLeader())
            InformFailure(ACK_HERO_REFUSE_PATH_NOT_FOUND);
    }
    else
    {
        move.GetWholeRoute(full);
        float fpLength = distanceXY2(lpUnit->GetCP(), move.ptDestination);
        if (distanceXY2(move.GetFinalPoint(), move.ptDestination) <= (std::max)(sqr(.001f), sqr(0.1f) * fpLength))
        {
            ShowFoundPath(full, move.ptDestination, CPlayer::PPT_MOVE, CPlayer::PPR_OK);
            if (!logic.GetPlayerLeader())
                InformFailure(ACK_HERO_ACK_MOVE);
        }
        else
        {
            ShowFoundPath(full, move.ptDestination, CPlayer::PPT_MOVE, CPlayer::PPR_FAILED);
            if (!logic.GetPlayerLeader())
                InformFailure(ACK_HERO_REFUSE_PATH_NOT_FOUND);
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// create damage directly or create an arrow
void CUnitServer::UseAttack(CMapObject *pTarget, SRPGAttackPortion &attackPortion,bool applyWeaponSpell,int projectileIndex,int projectileCount,const char* activeSkillCode,AttackCallbackOrigin origin)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    auto*mod=ModRuntime::Current();
    auto weapon=mod?mod->AttackWeapon(attackPortion):std::shared_ptr<CItemWeapon>();
    CItemWeapon*usedWeapon=weapon?weapon.get():lpUnit->GetCurrentQWeapon();
    const bool spellLeftHand=mod&&mod->AttackIsLeft(attackPortion);
    GameJournal::SpellObservation journalSpell;
    CPlot3D journalPosition;
    if (activeSkillCode) {
        journalSpell = GameJournal::CaptureSpell(lpUnit, pTarget);
        journalPosition = pTarget->GetCP();
    }
    // В новом бою чары ждут попадания (ProcessAttackPortionOwned), стрела несёт их с собой.
    if (applyWeaponSpell && origin != AttackCallbackOrigin::Original && mod && pTarget->WhoAmI() == HPC_UNIT &&
        mod->HoldWeaponSpell(attackPortion))
        applyWeaponSpell = false;
    // Keep the launch weapon alive through delivery and its trigger spell.
    struct Cleanup{CModPackage*mod;SRPGAttackPortion&ap;~Cleanup(){if(mod)mod->ForgetAttack(ap);}} cleanup{mod,attackPortion};
    // Keep JMV staff projectiles; the retail/ASI path uses an arrow figure.
    const bool staffProjectile = mod && mod->CombatSetting("JMVAttacks") && usedWeapon &&
        (usedWeapon->GetWeaponType() == RPGWST_HANDS3 || usedWeapon->GetWeaponType() == RPGWST_HANDS7);
    bool bow = IsEquippedRangedWeapon(usedWeapon) && !staffProjectile;
    if (bow)
    {
        CEffectArrowFigure *pArrow;
        pArrow = (CEffectArrowFigure *)(pWS->GetEffectManager())
                     ->CreateData(ETypeIDs(HPC_EFFECTARROWFIGURE));
        if (!pArrow)
            return;
        CPlot3D launch=GetUnit()->GetUnitHeadPosition();if(projectileCount>1)launch.x+=projectileIndex==0?-.08f:.08f;
        pArrow->SetCP(launch);
        pArrow->SetTarget(pTarget->GetID());
        pArrow->nAttackerID = GetUnit()->GetID();
        pArrow->bNewArrow = true;
        pArrow->attackPortion = attackPortion;
        if(auto*mod=ModRuntime::Current())mod->MoveAttack(attackPortion,pArrow->attackPortion);
        pWS->AddEffect(pArrow);
        if(projectileIndex==0&&activeSkillCode){
            const char* resource=!_stricmp(activeSkillCode,"doubleshot")?"skills\\doubleshot\\1.wav":
                !_stricmp(activeSkillCode,"preciseshot")?"skills\\preciseshot\\1.wav":nullptr;
            if(resource)if(auto*sound=theWorld.GetSoundManager())sound->BeginFX(resource,8000,launch,5,25,FALSE);
        }
    }
    else if(mod&&mod->CombatSetting("JMVAttacks")&&usedWeapon&&
            (usedWeapon->GetWeaponType()==RPGWST_HANDS3||usedWeapon->GetWeaponType()==RPGWST_HANDS7))
    {
        auto*arrow=static_cast<CEffectArrow*>(pWS->GetEffectManager()->CreateData(ETypeIDs(HPC_EFFECTARROW)));
        if(!arrow)return;
        bool left=mod->AttackIsLeft(attackPortion);
        CUnit*model=theWorld.GetMapObjectManager()?theWorld.GetUnit(lpUnit->GetID()):nullptr;
        arrow->SetCP((model?model:lpUnit)->GetWeaponCastPoint(usedWeapon,left));
        arrow->SetTarget(pTarget->GetID());arrow->nAttackerID=lpUnit->GetID();
        arrow->color=CPlot3D(1,1,1);arrow->fpRange=1;arrow->fpScale=.25f;
        auto type=CItemWeapon::GetAttackType(usedWeapon->GetSubtypeID());
        arrow->typeID=type==RPGAT_TERMICAL?PTID_STAFFARROWFIRE:type==RPGAT_ELECTRICAL?PTID_STAFFARROWLIGHT:PTID_STAFFARROWWATER;
        arrow->szSoundName="magic\\Firearrow\\circle.wav";
        arrow->SetWeaponAttack(attackPortion);
        pWS->AddEffect(arrow);
    }
    else if(mod && mod->CombatSetting("JMVAttacks") &&
            ModMonsterProjectiles::Classify(lpUnit->GetPrototype()->szName).ranged)
    {
        const auto kind=ModMonsterProjectiles::Classify(lpUnit->GetPrototype()->szName);
        auto*arrow=static_cast<CEffectArrow*>(pWS->GetEffectManager()->CreateData(ETypeIDs(HPC_EFFECTARROW)));
        if(!arrow)return;
        CUnit*model=theWorld.GetMapObjectManager()?theWorld.GetUnit(lpUnit->GetID()):nullptr;
        arrow->SetCP((model?model:lpUnit)->GetWeaponCastPoint(nullptr,false));
        arrow->SetTarget(pTarget->GetID());arrow->nAttackerID=lpUnit->GetID();
        SAttackParams params;lpUnit->GetAttackParams(params);
        arrow->typeID=kind.acid?PTID_STAFFARROWACID:
            params.rpgAttackType==RPGAT_TERMICAL?PTID_STAFFARROWFIRE:
            params.rpgAttackType==RPGAT_ELECTRICAL?PTID_STAFFARROWLIGHT:PTID_STAFFARROWWATER;
        arrow->color=CPlot3D(1,1,1);arrow->fpRange=kind.acid?.01f:1.f;arrow->fpScale=.25f;
        arrow->szSoundName="magic\\Firearrow\\circle.wav";
        // Existing engine-owned payload is retained through delivery, not a stack pointer.
        arrow->SetWeaponAttack(attackPortion);
        pWS->AddEffect(arrow);
        static unsigned notes=0;
        if(notes++<48)EngineDiagnostics::Event("Monster projectile attacker=%d target=%d prototype=%s type=%d acid=%d",
            lpUnit->GetID(),pTarget->GetID(),lpUnit->GetPrototype()->szName.GetString(),int(arrow->typeID),kind.acid?1:0);
    }
    else if (origin != AttackCallbackOrigin::Original)
    {
        CMapObjectServer *victimStats = pTarget->WhoAmI() == HPC_UNIT ?
            static_cast<CUnitServer *>(static_cast<CUnit *>(pTarget)->GetUnitSpecific())->GetMapObjectServer() : nullptr;
        const float hpBefore = victimStats ? victimStats->GetCurrentHP() : -1;
        pTarget->ProcessAttackPortion(&attackPortion, GetUnit(), GetUnit());
        TraceMeleeReach(2, pTarget, usedWeapon, -1, hpBefore,
                        victimStats ? victimStats->GetCurrentHP() : -1);
    }
    if(activeSkillCode) GameJournal::ObserveSpell(journalSpell, activeSkillCode, -1, 1, journalPosition.x, journalPosition.y, journalPosition.z);
    if(origin != AttackCallbackOrigin::Original && applyWeaponSpell)UseCurrentWeaponSpell(pTarget,usedWeapon,spellLeftHand);
    // produce some sound so enemies should know that you are doing something
    if (attackPortion.fBackStabMultiplier == 1) // not a backstab
        pWS->aiMap.marks.ProduceSoundFootstep(this, GetFSSoundNativeDetect() * AI_ATTACK_SOUND);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UseAttackStart(CMapObject *pTarget, ERPGHitLocations eAttackLocation,
                                 bool bCalledShot, bool leftHand)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    BOOL bBackstab = FALSE;
    //
    ASSERT(eAttackLocation < RPGHL_UNKNOWN);
    CModPackage *creationMod = ModRuntime::Current();
    if (creationMod && ModConditionalCombat::OrdinaryCreation(
            creationMod->CombatSetting("JMVShit")!=0, creationMod->CombatSetting("JMVAttacks")!=0,
            ModSkills::Slot(curCommand.dwParam)>=0, leftHand))
    {
        CPlot3D toTarget = pTarget->GetCP() - GetUnit()->GetCP();
        float length = fabs(toTarget);
        if (length > 0) toTarget /= length;
        bBackstab = ModConditionalCombat::RetailRear(GetUnit()->GetOwner()!=nullptr,
            IsCurrentWeaponABow(), pTarget->GetYAxis()*toTarget);
        if (pTarget->WhoAmI()==HPC_UNIT &&
            ((CUnitServer *)((CUnit *)pTarget)->GetUnitSpecific())->IsAggressive()) bBackstab=FALSE;
        CreateConditionalRetailAttackPortion(level1AP,bBackstab,eAttackLocation,bCalledShot);
        return;
    }
    bBackstab = GetUnit()->IsBackstab(pTarget);
    // backstab по агрессивным не проходит
    if (pTarget->WhoAmI() == HPC_UNIT &&
        ((CUnitServer *)((CUnit *)pTarget)->GetUnitSpecific())->IsAggressive())
        bBackstab = FALSE;
    // check if we are using a bow then create arrow else process damage directly
    if (IsCurrentWeaponABow())
    {
        CModPackage *mod = ModRuntime::Current();
        const BOOL rangedBackstab = mod &&
            (mod->CombatSetting("JMVRangedBackstab") || mod->CombatSetting("JMV136"));
        CreateCurrentWeaponAttackPortion(level1AP, rangedBackstab ? bBackstab : FALSE,
                                         eAttackLocation, bCalledShot, leftHand);
    }
    else
        CreateCurrentWeaponAttackPortion(level1AP, bBackstab, eAttackLocation, bCalledShot,leftHand);
}
/////////////////////////////////////////////////////////////////////////////////////
// create attack portion with current weapon.
// take in account skills in weapon proficiency class
BOOL CUnitServer::CreateConditionalRetailAttackPortion(SRPGAttackPortion &ap, BOOL bBackstab,
                                                       ERPGHitLocations eAttackLocation, bool bCalledShot)
{
    auto *mod=ModRuntime::Current();
    const bool personage=IsIDofPersonage(lpUnit->GetID());
    const int slot=int(lpUnit->GetCurrentWeaponSlotIndex());
    CItemWeapon *weapon=slot>=0&&slot<QI_MAX_WEAPONS?lpUnit->GetQWeapon(slot):nullptr;
    ModConditionalCombat::CreationBackend b;
    b.clear=[&](){mod->ForgetAttack(ap);ap.Clear();};
    b.native=[&](){
        memcpy(ap.fpAttacks,rpgUnitStats.fpNAWAttacks,sizeof(float)*RPG_NUM_ATTACK_TYPES);
        ap.nSkill=0;
        ap.fpToHit=rpgUnitStats.fpNAWToHit*(personage?1.f:theAIGeneralSettings.fAttackLevels[theSettings.nDifficultyLevel]);
        float jitter=rpgUnitStats.fpNAWDamageRnd?float(random.Get(MINT(rpgUnitStats.fpNAWDamageRnd*100.f)))*.01f:0.f;
        ap.fpDamage=rpgUnitStats.fpNAWDamageMin+jitter;
    };
    b.weapon=[&](){
        weapon->GetDamageDistribution(ap.fpAttacks);ap.nSkill=weapon->GetProficiencyClass();
        ap.fpToHit=ModConditionalCombat::WeaponToHit(Dice(static_cast<int>(RPG_CONST_X)),static_cast<int>(RPG_CONST_X));
        ap.fpDamage=weapon->GetRandomDamage();
    };
    b.modified=[&](){ap.fpDamage=mod->ConditionalRetailDamage(rpgUnitStats,*lpUnit,ap.fpDamage);};
    b.metadata=[&](){
        ap.hl=eAttackLocation;ap.bAreaEffect=FALSE;
        ap.fBackStabMultiplier=bBackstab?rpgUnitStats.GetBackstabDamageMultiplier(GetUnit()):1.f;
        if(lpUnit->GetOwner()&&lpUnit->GetOwner()->bGod>=3)ap.MakeDeadlyAttack();
        ap.bCalledShot=bCalledShot;
    };
    ModConditionalCombat::CreateRetail(ModConditionalCombat::RetailWeapon(personage,slot,weapon!=nullptr),b);
    return TRUE;
}

BOOL CUnitServer::CreateCurrentWeaponAttackPortion(SRPGAttackPortion &ap, BOOL bBackstab,
                                                   ERPGHitLocations eAttackLocation,
                                                   bool bCalledShot, bool leftHand)
{
    bool bHero = IsIDofPersonage(lpUnit->GetID());
    float fpDamageRandom = 0;
    auto*mod=ModRuntime::Current();float roll=mod?float(ModNativeCrtRandom::Random(100)):0;
    int weaponSlot=mod?mod->AttackSlot(*lpUnit,leftHand):int(lpUnit->dwCurrentWeapon);
    CItemWeapon*selectedWeapon=weaponSlot>=0&&weaponSlot<QI_MAX_WEAPONS?lpUnit->GetQWeapon(weaponSlot):nullptr;
    if(mod){mod->ForgetAttack(ap);if(leftHand)bBackstab=FALSE;}
    if(mod&&bBackstab){auto*w=lpUnit->GetCurrentQWeapon();if(mod->CombatSetting("JMVDaggerCritical"))roll=w&&w->GetWeaponType()==RPGWST_DAGGER?-2.f:0.f;else if(mod->CombatSetting("JMV136"))roll=0;}

    ap.Clear();

    if ((!mod && !bHero) || !selectedWeapon)
    {
        // create attack portion with native weapon
        memcpy(ap.fpAttacks, rpgUnitStats.fpNAWAttacks, sizeof(float) * RPG_NUM_ATTACK_TYPES);
        ap.nSkill = 0;
        ap.fpToHit = rpgUnitStats.fpNAWToHit *
                     (bHero ? 1.0f
                            : theAIGeneralSettings.fAttackLevels[theSettings.nDifficultyLevel]);
        if (rpgUnitStats.fpNAWDamageRnd)
            fpDamageRandom = float(random.Get(MINT(rpgUnitStats.fpNAWDamageRnd * 100.0f))) * 0.01f;
        ap.fpDamage = rpgUnitStats.fpNAWDamageMin + fpDamageRandom;
    }
    else
    {
        CItemWeapon *lpWeapon = selectedWeapon;

        lpWeapon->GetDamageDistribution(ap.fpAttacks);
        ap.nSkill = lpWeapon->GetProficiencyClass();
        ap.fpToHit = 2 * (mod ? ModNativeCrtRandom::Dice(static_cast<int>(RPG_CONST_X)) : Dice(static_cast<int>(RPG_CONST_X))) - (RPG_CONST_X + 1);
        ap.fpDamage = lpWeapon->GetRandomDamage();
        if(mod){int leftSlot=mod->AttackSlot(*lpUnit,true);float lo=mod->ModifiedDamage(rpgUnitStats,*lpUnit,lpWeapon->GetDamageMin(),roll,leftSlot,leftHand);float hi=mod->ModifiedDamage(rpgUnitStats,*lpUnit,lpWeapon->GetDamageMax(),roll,leftSlot,leftHand);ap.fpDamage=random.GetFloat(lo,hi);}
    }
    //
    if(mod){if(!selectedWeapon)ap.fpDamage=mod->ModifiedDamage(rpgUnitStats,*lpUnit,ap.fpDamage,roll);}
    else ap.fpDamage = rpgUnitStats.GetModifiedDamage(lpUnit, ap.fpDamage);
    //
    ap.hl = eAttackLocation;
    ap.bAreaEffect = FALSE;
    if (bBackstab)
        ap.fBackStabMultiplier = rpgUnitStats.GetBackstabDamageMultiplier(GetUnit());
    else
        ap.fBackStabMultiplier = 1.0f;

    const bool deadly = lpUnit->GetOwner() && lpUnit->GetOwner()->bGod >= 3;
    if (deadly)
        ap.MakeDeadlyAttack();
    ap.bCalledShot = bCalledShot;
    if(mod&&mod->CombatSetting("JMVAttacks"))mod->RememberAttack(rpgUnitStats,*lpUnit,ap,roll,leftHand);
    if (mod && !deadly && NewCombat::Enabled() && eAttackLocation < RPGHL_ALL)
    {
        const auto rules = NewCombat::Current();
        NewCombat::Strike strike = NewCombat::StrikeOf(rules, *this, leftHand);
        strike.aimed = bCalledShot;
        strike.part = int(eAttackLocation);
        strike.backstab = bBackstab != FALSE;
        strike.critRoll = random.GetFloat(0, 100);
        memcpy(ap.fpAttacks, strike.share, sizeof(ap.fpAttacks));
        ap.fpDamage = random.GetFloat(strike.damage.low, strike.damage.high);
        mod->RememberStrike(ap, strike, selectedWeapon, leftHand);
        talents.riposte = INT_MIN; // «Зуб за зуб» усиливает один удар
    }
    ModFinalGolem::CaptureDamageTypes(lpUnit,ap);

    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UseCurrentWeaponSpell(CMapObject *pTarget, CItemWeapon *attackWeapon, bool leftHand, bool delivered)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CItemWeapon *pWeapon;
    CSpell *pSpell;
    pWeapon = attackWeapon?attackWeapon:lpUnit->GetCurrentQWeapon();
    if (!pWeapon)
        return;
    pSpell = pWeapon->GetSpell(0);
    if (pSpell && pSpell->IsItemTrigger() && pWeapon->GetMP() >= pSpell->GetManaCost())
    {
        SpendItemMana(pWeapon, pSpell->GetManaCost());
        static unsigned triggerNotes=0;
        const bool self=ModItemSpells::WeaponHealingTargetsSelf(pSpell->GetPrototype()->szName);
        if(triggerNotes++<32)EngineDiagnostics::Event("P01 weapon spell item=%d spell=%u left=%d self=%d cost=%g",pWeapon->GetID(),pSpell->GetSubtypeID()>>16,leftHand?1:0,self?1:0,pSpell->GetManaCost());
        if(self)
            theWorldServer.CastSpell(pSpell, GetUnit(), GetUnit()->GetCP(), GetUnit(), GetUnit()->GetCP());
        else
        {
            // Стрела уже долетела: её чары начинаются у цели, а не летят от стрелка второй раз.
            CPlot3D source = pTarget->GetCP();
            if (delivered)
            {
                CPlot3D path = GetUnit()->GetCP() - source;
                path.z = 0;
                const float length = fabs(path);
                if (length > 1)
                    path /= length;
                source += path;
                source.z = static_cast<CUnit *>(pTarget)->GetUnitHeadPosition().z;
            }
            CEffectSpell::LaunchScope launch(delivered ? &source : nullptr);
            theWorldServer.CastSpell(pSpell, GetUnit(), GetUnit()->GetWeaponCastPoint(pWeapon,leftHand),
                                     pTarget, pTarget->GetCP());
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UseArmorSpells(bool bBeforeAttack)
{
    auto useItemSpell = [&](CItem* item, bool shield)
    {
        CSpell* spell = item->GetSpell(0);
        if (!spell || !spell->IsItemTrigger()) return;
        const int spellID = spell->GetSubtypeID() >> 16;
        const int filterID = shield ? spellID : BYTE(spellID);
        const bool suppressed = ModItemSpells::Suppressed(filterID, spell->GetPower(), shield,
            static_cast<int>(lpUnit->spellEffects.GetSize()), [&](int i)->const CSpellEffect& { return lpUnit->spellEffects[i]; });
        static unsigned suppressedNotes=0;
        if(suppressed&&suppressedNotes++<16)EngineDiagnostics::Event("P01 existing effect skips item=%d spell=%d shield=%d power=%g",item->GetID(),filterID,shield?1:0,spell->GetPower());
        if (!ModItemSpells::CanTrigger(true, item->GetMP(), spell->GetManaCost(), suppressed)) return;
        auto* mod = ModRuntime::Current();
        const int healAfterHit = mod ? mod->CombatSetting("JMVHealAfterHit") : 0;
        if (!ModItemSpells::TriggerPhase(shield?spellID:BYTE(spellID), bBeforeAttack, shield, healAfterHit)) return;
        static unsigned triggerNotes=0;
        if(triggerNotes++<32)EngineDiagnostics::Event("P01 armor/shield spell item=%d spell=%d shield=%d before=%d mana=%g cost=%g",item->GetID(),spellID,shield?1:0,bBeforeAttack?1:0,item->GetMP(),spell->GetManaCost());
        SpendItemMana(item, spell->GetManaCost());
        theWorldServer.CastSpell(spell, GetUnit(), GetUnit()->GetCP(), GetUnit(), GetUnit()->GetCP());
    };
    CItemWeapon* current = lpUnit->GetCurrentQWeapon();
    const int leftSlot = current ? ModStats::LeftHand(*lpUnit) : -1;
    // Native shield slots precede armor; only the equipped left shield is eligible.
    for (int i = 0; i < 4; ++i)
    {
        CItemWeapon* weapon = lpUnit->GetQWeapon(i);
        if (weapon && ModItemSpells::IsActiveShield(current!=nullptr,leftSlot,i,weapon->GetWeaponType()))
            useItemSpell(weapon,true);
    }
    for (int i = 0; i < RPG_NUM_ARMOR_TYPES; ++i)
        if (CItemArmor* armor = lpUnit->GetQArmor(i)) useItemSpell(armor,false);
}

/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GetAttackParams(SAttackParams &params) const
{
    if(auto*mod=ModRuntime::Current()){mod->AttackParams(rpgUnitStats,*lpUnit,params,float(ModNativeCrtRandom::Random(100)));return;}
    bool bHero = IsIDofPersonage(lpUnit->GetID());
    CItemWeapon *pWeapon = lpUnit->GetCurrentQWeapon();
    int i;

    if (!bHero || pWeapon == 0)
    {
        params.fDamageMin = rpgUnitStats.fpNAWDamageMin;
        params.fDamageMax = rpgUnitStats.fpNAWDamageMin + rpgUnitStats.fpNAWDamageRnd;
        params.nAttack = static_cast<int>(rpgUnitStats.fpNAWToHit);
        params.nDefense = static_cast<int>(rpgUnitStats.fpNAWParry);
        params.fWeaponWeight = rpgUnitStats.fpNAWWeight;
        //
        if (pWeapon != 0) // get attack and weapon type from the weapon
        {
            params.rpgWeaponType = pWeapon->GetWeaponType();
            params.rpgAttackType = CItemWeapon::GetAttackType(pWeapon->GetSubtypeID());
        }
        else // get attack and weapon type from the race model
        {
            params.rpgWeaponType = rpgUnitStats.rpgNAWWeaponType;
            const SUDBRaceModel *pRaceModel = lpUnit->GetRaceModel();
            for (i = 0; i < RPG_NUM_ATTACK_TYPES; ++i)
            {
                if (pRaceModel->attacks[i] != 0)
                {
                    params.rpgAttackType = static_cast<ERPGAttackTypes>(i);
                    break;
                }
            }
        }
    }
    else
    {
        params.fDamageMin = pWeapon->GetDamageMin();
        params.fDamageMax = pWeapon->GetDamageMax();
        params.rpgWeaponType = pWeapon->GetWeaponType();
        params.rpgAttackType = CItemWeapon::GetAttackType(pWeapon->GetSubtypeID());
        params.fWeaponWeight = pWeapon->CItem::GetWeight();
        params.nAttack = static_cast<int>(rpgUnitStats.GetWeaponSkillLevel(
                             params.rpgWeaponType,
                             const_cast<CUnit *>(const_cast<CUnitServer *>(this)->GetUnit())) +
                         pWeapon->GetAtackBonus());
        params.nDefense = static_cast<int>(rpgUnitStats.GetWeaponSkillLevel(
                              params.rpgWeaponType,
                              const_cast<CUnit *>(const_cast<CUnitServer *>(this)->GetUnit())) +
                          pWeapon->GetDefenceBonus());
        //
        params.rpgAttackType = CItemWeapon::GetAttackType(pWeapon->GetSubtypeID());
    }
    // we can't defend with the bow class weapons
    if ((params.rpgWeaponType == RPGWST_BOW) || (params.rpgWeaponType == RPGWST_CROSSBOW))
        params.nDefense = 0;
    // correct damage params with spells
    params.fDamageMax = rpgUnitStats.GetModifiedDamage(lpUnit, params.fDamageMax);
    params.fDamageMin = rpgUnitStats.GetModifiedDamage(lpUnit, params.fDamageMin);
    //
    params.fToHitRandom = rpgUnitStats.fpNAWToHitRandom;
    //
    params.ApplyDifficultyLevel(bHero);
}
/////////////////////////////////////////////////////////////////////////////////////
// return random to-hit value
float CUnitServer::GetToHit(CUnitServer *pAttacker, bool bBackstab) const
{
    SAttackParams apAttacker, apDefender;
    auto*mod=ModRuntime::Current();
    const int spellAddonHitMode = mod ? mod->SpellAddon().Feature19() : 0;
    const bool spellAddonHit = spellAddonHitMode >= 1;
    const float rangeDivisor = spellAddonHit
        ? mod->SpellAddon().Scalar(ModSpellAddon::ScalarKey::gameplay_range) : RPG_CONST_Z;
    if(mod&&ModConditionalCombat::Fallback(mod->CombatSetting("JMVShit")!=0,mod->CombatSetting("JMVAttacks")!=0)){
        mod->ConditionalAttackParams(*pAttacker->GetRPGStats(),*pAttacker->lpUnit,apAttacker,true);
        mod->ConditionalAttackParams(*const_cast<CUnitServer*>(this)->GetRPGStats(),*lpUnit,apDefender,true);
        float distance = spellAddonHit
            ? NumericPolicy::DistanceModifier(fabs(lpUnit->GetCP()-pAttacker->lpUnit->GetCP())*2.f,
                                         rangeDivisor, lpUnit->GetAttackDistance())
            : fabs(lpUnit->GetCP()-pAttacker->lpUnit->GetCP())*2.f/(RPG_CONST_Z*lpUnit->GetAttackDistance()*2.f);
        float jitter=apAttacker.fToHitRandom>0?2.f*random.Get(MINT(apAttacker.fToHitRandom))-(apAttacker.fToHitRandom+1):0.f;
        CombatFeed::NoteBase(apAttacker.nAttack,apAttacker.fToHitRandom,jitter,distance,0,apAttacker.fDamageMin,apAttacker.fDamageMax);
        return ModConditionalCombat::Base(float(apAttacker.nAttack),jitter,distance);
    }
    pAttacker->GetAttackParams(apAttacker);
    GetAttackParams(apDefender);
    bool jmv=ModRuntime::Current()&&ModRuntime::Current()->CombatSetting("JMVAttacks");
    float fWeightBonus = spellAddonHit
        ? NumericPolicy::WeightBonus(mod->SpellAddon().Scalar(ModSpellAddon::ScalarKey::gameplay_weight),
                               apAttacker.fWeaponWeight, apDefender.fWeaponWeight)
        : apAttacker.fWeaponWeight / (RPG_CONST_Y * apDefender.fWeaponWeight);
    float fDistanceModifier = spellAddonHit
        ? NumericPolicy::DistanceModifier(fabs(lpUnit->GetCP() - pAttacker->lpUnit->GetCP()) * 2.0f,
                                     rangeDivisor, lpUnit->GetAttackDistance())
        : fabs(lpUnit->GetCP() - pAttacker->lpUnit->GetCP()) * 2.0f /
          (RPG_CONST_Z * lpUnit->GetAttackDistance() * 2.0f);
    float fToHitRandom = 0;
    if (apAttacker.fToHitRandom > 0)
        fToHitRandom = 2.0f * random.Get(MINT(apAttacker.fToHitRandom)) -
                       (apAttacker.fToHitRandom + 1);

    if(!jmv)if(auto*mod=ModRuntime::Current()){if(mod->CombatSetting("DistanceModifier"))fDistanceModifier=0;if(mod->CombatSetting("WeightBonus"))fWeightBonus=0;}
    float fToHit = static_cast<float>(apAttacker.nAttack) + fToHitRandom - fDistanceModifier;
    const bool bUseWeight = !jmv&&!bBackstab && spellAddonHitMode != 2;
    if (bUseWeight)
        fToHit += fWeightBonus;
    CombatFeed::NoteBase(apAttacker.nAttack, apAttacker.fToHitRandom, fToHitRandom, fDistanceModifier,
                         bUseWeight ? fWeightBonus : 0.f, apAttacker.fDamageMin, apAttacker.fDamageMax);

    return Max(0.0f, fToHit);
}
