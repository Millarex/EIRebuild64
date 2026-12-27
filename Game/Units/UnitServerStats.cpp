#include "StdAfx.h"
#include "UnitServer.h"
#include "../Encounters/ModGolemReflect.h"
#include "../Magic/ModTacticalSpells.h"
#include "../Rpg/ModStatRules.h"
#include "../Combat/NewCombatRules.h"
#include "../AI/aiSettings.h"
// CUnitServer: параметры RPG, броня, оружие и заметность.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
// определить AI класс юнита по его радиусу и высоте
static DWORD CalcUnitClass(float fpR, float fpH)
{
    if (fpR > 1.5f)
        return 7;
    if (fpR > 0.85f)
    {
        if (fpH > 1.7f)
            return 6;
        else
            return 5;
    }
    if (fpH < 0.6f)
        return 1;
    if (fpH < 1.2f)
        return 2;
    if (fpH < 1.9f)
        return 3;
    return 4;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::SetRPGStats(SRPGUnitStats *lpRPGNewUnitStats)
{
    rpgUnitStats = *lpRPGNewUnitStats;
    lpUnit->SetUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);
    //
    RecalcRPGStats();       // perform first stage recalc with health distribution
    rpgUnitStats.HealAll(); // heal all hit locations
    RecalcRPGStats();       // perform recalc damage modifiers with distributed health
    // restore HP and MP
    GetMapObjectServer()->GetRPGStats()->ssHP.fpCurrent =
        GetMapObjectServer()->GetRPGStats()->ssHP.fpMax;
    GetMapObjectServer()->GetRPGStats()->ssMP.fpCurrent =
        GetMapObjectServer()->GetRPGStats()->ssMP.fpMax;
}
/////////////////////////////////////////////////////////////////////////////////////
// calc AI class for this unit, assuming bounding volume has been loaded here
void CUnitServer::RecalcAIClass()
{
    ASSERT(lpUnit->bv.fpRadius > 0);
    if ((rpgUnitStats.dwLocomotion == 2 || rpgUnitStats.dwLocomotion == 3))
    {
        rpgUnitStats.wAIClassLie = 0;
        rpgUnitStats.wAIClassStay = 0;
    }
    else
    {
        // CRAP - ai class calc is incorrect, radius is incorrect
        float fpRadius = lpUnit->GetUnitRadius(); // * 2;
        float fpHeight = lpUnit->GetUnitHeight() * GetUnit()->GetRaceModel()->fHeadHeight;
        if (lpUnit->GetTypeID() == MOTID_HUMAN)
            fpHeight = Min(fpHeight, 1.89f);
        rpgUnitStats.wAIClassStay = static_cast<WORD>(CalcUnitClass(fpRadius, fpHeight));
        rpgUnitStats.wAIClassLie = static_cast<WORD>(CalcUnitClass(fpRadius, fpHeight * 0.2f));
        rpgUnitStats.wAIClassCrawl = static_cast<WORD>(CalcUnitClass(fpRadius, fpHeight * 0.6f));
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::ChangeSpeedWithSpell()
{
    float factor=ModRuntime::Current()?ModRuntime::Current()->CrippledSpeed(*lpUnit):1;
    if(factor!=lastCrippledFactor){lastCrippledFactor=factor;L1SpeedChanged();}
    if (auto* mod = ModRuntime::Current(); mod && mod->SpellAddon().Feature29() == 1)
        SyncNpcMagicState();
    else
    {
        if (lpUnit->HasSpellEffect(SPELL_ID_FEEBLEMIND) &&
            rpgUnitStats.rpgNAWWeaponType != RPGWST_MAGIC)
            lpUnit->SetFlag(UNIT_FEEBLED);
        else
            lpUnit->ResetFlag(UNIT_FEEBLED);
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::ComplectionChanged()
{
    bool bRv;
    if (lpUnit->IsDead())
        return;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    pWS->aiMap.RemoveObject(lpUnit);
    // reload bounding volumes
    lpUnit->LoadFigureBoundingVolumes(lpUnit->GetMaskName());
    //
    lpUnit->RecalcAIClass();
    lpUnit->RecalcAIParams();
    if (!pWS->aiMap.CanPutUnitRelaxed(lpUnit))
    {
        // оказывается юнит теперь нельзя поставить на старое место - перенесем его на новое
        CPlot3D ptNewPlace = lpUnit->GetCP();
        if (!pWS->aiMap.FindUnitPosition(lpUnit, lpUnit->GetCP(), ptNewPlace))
        {
            // this unit is unlucky :)
            SRPGAttackPortion overDose;
            overDose.MakeDeadlyAttack();
            ProcessAttackPortion(&overDose, 0, 0);
            ASSERT(lpUnit->IsDead());
            ptNewPlace = lpUnit->GetCP();
        }
        else
            lpUnit->SetCP(ptNewPlace);
    }
    //
    bRv = theWorldServer.aiMap.AddObject(lpUnit);
    ASSERT(bRv);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GetRPGStats(SRPGUnitStats *pRPGNewUnitStats)
{
    *pRPGNewUnitStats = rpgUnitStats;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GainExperience(float fpExp)
{
    rpgUnitStats.GainExperienceInCombat(lpUnit, fpExp);
    if (CPlayer *owner = lpUnit->GetOwner(); owner && owner->IsMainHero(lpUnit))
        static_cast<CWorldServer *>(GetWorld())->CreditBaseCompanions(*owner, fpExp);
    RecalcRPGStats();
}
/////////////////////////////////////////////////////////////////////////////////////
BOOL CUnitServer::RecalcRPGStats(bool bStrengthChanged)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    int nTime = pWS->GetSegmentTimeCounter();
    float fpOldAction = rpgUnitStats.action.fpEffectiveValue;
    //
    if (bStrengthChanged)
        rpgUnitStats.StrengthChanged(GetMapObjectServer()->GetRPGStats(), lpUnit);
    rpgUnitStats.RecalcStats(GetMapObjectServer()->GetRPGStats(), lpUnit);
    if (nCanAttackTime > nTime)
        nCanAttackTime = nTime + Float2Int((nCanAttackTime - nTime) * fpOldAction /
                                           rpgUnitStats.action.fpEffectiveValue);
    AddUpdateMask(CMapObject::VLD_MASK_STATS); // this will force exportstats
    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::CalcUnifiedDefend()
{
    SRPGCommonStats &stats = *GetMapObjectServer()->GetRPGStats();
    rpgUnitStats.ExportAbsorbs(GetUnit(), &stats, rpgDefend);
    // calc to hit for defender
    float fDefenceModifier = lpUnit->IsHero() ? 1.0f
                                              : theAIGeneralSettings
                                                    .fDefenceLevels[theSettings.nDifficultyLevel];
    CItemWeapon *pWeapon = lpUnit->GetCurrentQWeapon();
    if (!lpUnit->GetOwner() || pWeapon == 0)
        rpgDefend.wToHit = static_cast<WORD>(rpgUnitStats.fpNAWParry * fDefenceModifier);
    else
        rpgDefend.wToHit = static_cast<WORD>(rpgUnitStats.GetWeaponSkillLevel(pWeapon->GetWeaponType(), lpUnit) *
                           fDefenceModifier);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::ExportStats()
{
    const BYTE bMove = lpUnit->rpgUserUnitStats.cMove;
    BYTE bSpeeds[4];
    memcpy(bSpeeds, lpUnit->rpgUserUnitStats.cSpeeds, 4);
    rpgUnitStats.Export(lpUnit, &lpUnit->rpgUserUnitStats);
    rpgUnitStats.bFlags = 0;
    CalcUnifiedDefend();
    AddUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);
    // Маршрут этого шага сервер уже рассчитал по прежней скорости, а клиент получит его вместе с новой и
    // разойдётся с сервером до следующего маршрута. Маршрут, отправленный раньше, обе стороны доводят одинаково.
    const bool bRouteOutdated = bMove != lpUnit->rpgUserUnitStats.cMove &&
                                lpUnit->update.IsUpdateMask(CMapObject::VLD_MASK_ROUTE);
    if (bRouteOutdated || memcmp(bSpeeds, lpUnit->rpgUserUnitStats.cSpeeds, 4) != 0)
        L1SpeedChanged();
}
/////////////////////////////////////////////////////////////////////////////////////
// wear new armor
bool CUnitServer::Wear(DWORD dwArmor)
{
    DWORD dwArmorType = theItemDatabase.armors[CItem::GetShape(dwArmor)]->dwTypeID;
    rpgUnitStats.Wear(lpUnit->lpArmors[dwArmorType]);
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::Remove(ERPGArmorTypes type)
{
    rpgUnitStats.RecalcHitLocations(lpUnit);
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::RemoveAllArmors()
{
    rpgUnitStats.RemoveAllArmors();
}
/////////////////////////////////////////////////////////////////////////////////////
BOOL CUnitServer::NotifyItemsUpdated()
{
    RebuildContinousSpellsList();
    logic.caster.Initialize(lpUnit);
    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
// select quick weapon
BOOL CUnitServer::ChangeWeapon(DWORD dwQWeaponIndex)
{
    DWORD dwNewWeaponIndex = dwQWeaponIndex;
    CItem *lpNewWeapon = lpUnit->GetQWeapon(dwQWeaponIndex);

    if (lpNewWeapon && !lpNewWeapon->IsBroken())
        dwNewWeaponIndex = dwQWeaponIndex;
    else
        dwNewWeaponIndex = DWORD(-1);
    // assign new weapon
    AddUpdateMask(CMapObject::VLD_MASK_POSE);
    lpUnit->dwWishWeapon = lpUnit->dwCurrentWeapon = dwNewWeaponIndex;
    //
    if (lpUnit->GetOwner())
        logic.caster.Initialize(lpUnit);
    RebuildContinousSpellsList();

    if (!lpNewWeapon || lpNewWeapon->IsBroken())
        return FALSE;
    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
namespace {
struct RidingExposure {float sound, sight;};
bool RidingDetection(CUnit* unit,RidingExposure& exposure)
{
    auto* horse=unit->RiddenMount();
    auto* rider=horse ? unit : unit->MountedRider();
    if(!rider)return false;
    if(!horse)horse=unit;
    switch(rider->GetShowPose()) {
    case UP_RUN: exposure={2.f,2.f};break;
    case UP_CRAWL:case UP_LAY: exposure={.30f,.90f};break;
    default: exposure={1.f,1.f};break;
    }
    if(!horse->IsMoving())exposure.sound=0;
    return true;
}
}
float CUnitServer::GetVisionDetect() const
{
    RidingExposure riding;
    return RidingDetection(lpUnit,riding)?riding.sight:rpgUnitStats.percepts[RPGS_SIGHT].fpEffectiveValue*fpModVision;
}
float CUnitServer::GetFSSoundDetect() const
{
    RidingExposure riding;
    if(RidingDetection(lpUnit,riding))return riding.sound;
    // Щит в руке шумит. Считается здесь, а не при пересчёте характеристик: смена оружия их не пересчитывает.
    float shield=1;
    if(NewCombat::Enabled()&&lpUnit->GetOwner())if(auto*item=NewCombat::ShieldInHand(*lpUnit))
        shield+=NewCombat::ShieldNoise(NewCombat::Current(),item->CItem::GetWeight())*.01f;
    return rpgUnitStats.percepts[RPGS_HEARING].fpEffectiveValue*fpModSound*shield;
}
void CUnitServer::RecalcAIParams()
{
    CWorldServer *pWorld = (CWorldServer *)GetWorld();
    float fpNight = pWorld->GetNightPower();
    fpModSound = 1;
    fpModVision = 1;
    fpSModSound = 1;
    fpSModVision = rpgUnitStats.senses[RPGS_INFRA].fpEffectiveValue * fpNight / 100 + (1 - fpNight);
    fpSModVision *= pWorld->GetVisionBonus();

    switch (lpUnit->currentPose)
    {
    case UP_LAY:
        fpModVision *= AI_LAY_VISION;
        fpSModVision *= AI_LAY_SENSE_VISION;
        break;
    case UP_CRAWL:
        fpModVision *= AI_CRAWL_VISION;
        break;
    }

    if (L1IsMoving())
    {
        switch (lpUnit->currentPose)
        {
        case UP_LAY:
            fpModSound *= AI_LAY_SOUND;
            break;
        case UP_CRAWL:
            fpModSound *= AI_CRAWL_SOUND;
            break;
        }
        if (lpUnit->IsRunning())
        {
            fpModSound *= AI_RUN_SOUND;
            fpSModSound *= AI_RUN_SENSE_SOUND;
        }
    }
    else
        fpModSound = 0;
    if (L1IsAttacking())
    {
        // для кастования сферы senses увеличивать заметность не надо
        if (curCommand.cmd == UC_CASTPOINT || curCommand.cmd == UC_CASTUNIT)
        {
            CSpell *pSpell = GetSpell(curCommand.nQSpellNum);
            ASSERT(pSpell);
            if (pSpell && pSpell->GetMagicSchool() != RPGMS_SENSES)
                fpModVision *= AI_ATTACK_VISION;
        }
        //
    }
    CalcNewFootstepGenInterval();
}
// !!! SAVE/LOAD code
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
int CUnitServer::GetHeroLevel() const
{
    const CModPackage *mod = ModRuntime::Current();
    if (mod && mod->SpellAddon().Feature47() == 1)
    {
        const auto &profile = mod->SpellAddon();
        const float divisor = profile.Scalar(ModSpellAddon::ScalarKey::rebalanceengine_divlvla);
        const float multiplier = profile.Scalar(ModSpellAddon::ScalarKey::rebalanceengine_mullvla);
        const float addOutside = profile.Scalar(ModSpellAddon::ScalarKey::rebalanceengine_addlvla);
        const float addInside = profile.Scalar(ModSpellAddon::ScalarKey::rebalanceengine_addlvlb);
        return NumericPolicy::RebalancedHeroLevel(rpgUnitStats.fpExperience, divisor, multiplier,
                                                   addInside, addOutside);
    }
    float fPower = rpgUnitStats.fpExperience / theAIGeneralSettings.fConsiderModifier;
    return NumericPolicy::HeroLevelFromPower(fPower, theAIGeneralSettings.fConsiderLogBase);
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::HaveLowShapes() const
{
    return ((lpUnit->lpArmors[RPGAST_SHIRT] != 0) || (lpUnit->lpArmors[RPGAST_PANTS] != 0) ||
            (lpUnit->lpArmors[RPGAST_BOOTS] != 0) || (lpUnit->lpArmors[RPGAST_GLOVES] != 0));
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::HaveHighShapes() const
{
    return ((lpUnit->lpArmors[RPGAST_HELM] != 0) || (lpUnit->lpArmors[RPGAST_PLATE] != 0) ||
            (lpUnit->lpArmors[RPGAST_LEGGINGS] != 0));
}
