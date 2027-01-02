#include "StdAfx.h"
#include "UnitServer.h"
#include "../Diagnostics/EngineDiagnostics.h"
#include "../Magic/ModTacticalSpells.h"
#include "../Scripting/ModScriptMotion.h"
#include "../Combat/ModPreparedAttack.h"
#include "../Items/ModItemSpellPolicy.h"
#include "../AI/ModStealingPolicy.h"
#include "../Rpg/ModStatRules.h"
#include "../Rpg/Talents.h"
#include "../Combat/NewCombatRules.h"
#include "CastRhythm.h"
#include <cmath>
#include "../World/Hoover.h"
#include "../Players/PlayerServer.h"
#include "../Math/RandomGen.h"
#include "../UI/Console.h"
#include "../Effects/ParticleManager.h"
#include "../Items/ItemManager.h"
#include "../AI/aiSettings.h"
// CUnitServer: заклинания, предметы и умения.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
static ostream &aiLog = NConsole::ai;
/////////////////////////////////////////////////////////////////////////////////////
float CUnitServer::GetSpellRange(CSpell *pSpell)
{
    ASSERT(pSpell);
    if (pSpell)
        return pSpell->GetRange() + (Talents::Has(rpgUnitStats, Talents::Hunter) ? NewCombat::Current().hunterRange : 0);
    return 10;
}
/////////////////////////////////////////////////////////////////////////////////////
float CUnitServer::CastSpeed(CSpell *pSpell) const
{
    const bool simple = pSpell && pSpell->GetActionPoints() <= CastRhythm::kSimple;
    return talents.CastSpeed(NewCombat::Current(), theWorldServer.GetSegmentTimeCounter(),
                             simple && Talents::Has(rpgUnitStats, Talents::Weave));
}
/////////////////////////////////////////////////////////////////////////////////////
// Идёт чтение своего заклинания: после выпуска номер сбрасывается, у вещей в нём стоит старший бит.
bool CUnitServer::IsReading() const
{
    return eL1State == UL1_ATTACK && curCommand.IsCast() && (curCommand.nQSpellNum & 0x80000000) == 0;
}
/////////////////////////////////////////////////////////////////////////////////////
float CUnitServer::ReadingGuard() const
{
    if (!Talents::Has(rpgUnitStats, Talents::IronWill) || !IsReading())
        return 1;
    return 1 - NewCombat::Clamp(NewCombat::Current().willGuard, 0, 100) * .01f;
}
/////////////////////////////////////////////////////////////////////////////////////
int CUnitServer::GetSpellCastTime(CSpell *pSpell, int slot)
{
    if (NewCombat::Enabled()) {
        const bool personal = (slot & 0x80000000) == 0;
        const int time = ModSpells::CastTime(rpgUnitStats, pSpell, false, 0, personal);
        auto* item = personal ? nullptr : GetSpellQuickItem(slot);
        if (!item || item->GetQuickItemType() != IDB_WAND) return time;
        const float skill = rpgUnitStats.GetBaseAutoSkill(RPGASKL_MAGIC_COMBAT);
        return Float2Int(time / NewCombat::WeaveSpell(NewCombat::Current(), skill).speed);
    }
    if(auto*mod=ModRuntime::Current())if(mod->CombatSetting("UsePrototypeActionsForMobCast"))return ModSpells::CastTime(rpgUnitStats,pSpell,lpUnit&&lpUnit->GetOwner(),theSettings.nDifficultyLevel);
    if (!pSpell)
        return 0;
    float fpAction = rpgUnitStats.action.fpEffectiveValue;
    if (fpAction != 0)
        fpAction = 15 / fpAction;
    return Float2Int(pSpell->GetActionPoints() * fpAction);
}
/////////////////////////////////////////////////////////////////////////////////////
// получить итем со спелом по номеру
CItemQuick *CUnitServer::GetSpellQuickItem(int nQSpellNum)
{
    CItemQuick *pItem = lpUnit->GetQItem(nQSpellNum & 0x7fffffff);
    if (!pItem)
        return 0;
    if (pItem->WhoAmI() != HPC_ITEM_QUICK)
        return 0;
    if (pItem->GetQuickItemType() != IDB_WAND && pItem->GetQuickItemType() != IDB_SCROLL)
        return 0;
    return pItem;
}
/////////////////////////////////////////////////////////////////////////////////////
// проверить является ли итем под номером nQSpellNum поушеном
bool CUnitServer::IsPotion(int nQSpellNum)
{
    if ((nQSpellNum & 0x80000000) == 0)
        return false;
    CItemQuick *pItem = GetSpellQuickItem(nQSpellNum);
    if (!pItem || pItem->GetQuickItemType() != IDB_SCROLL)
        return false;
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// получить спелл по его номеру - либо из quickspells либо из wands или scrolls
CSpell *CUnitServer::GetSpell(int nQSpellNum)
{
    if (nQSpellNum & 0x80000000)
    {
        // wand
        CItemQuick *pItem = GetSpellQuickItem(nQSpellNum);
        if (!pItem)
            return 0;
        return pItem->GetSpell(0);
    }
    // simple quick spell
    return lpUnit->GetQSpell(nQSpellNum);
}
/////////////////////////////////////////////////////////////////////////////////////
CSpell *CUnitServer::GetSpell(const SUnitBasicCmd &cmd)
{
    return GetSpell(cmd.nQSpellNum);
}
/////////////////////////////////////////////////////////////////////////////////////
// check cast possibility with rpg system
void CUnitServer::SyncNpcMagicState()
{
    auto* mod = ModRuntime::Current();
    if (!lpUnit)
        return;
    if (mod && mod->SpellAddon().Feature29() == 1)
    {
        // ASI uses the actual HasSpellEffect return value as the quick-spell slot.
        const int slot = lpUnit->HasSpellEffect(SPELL_ID_FEEBLEMIND);
        bool feebled = slot && rpgUnitStats.rpgNAWWeaponType != RPGWST_MAGIC;
        if (!feebled)
        {
            CSpell* spell = lpUnit->GetQSpell(slot);
            feebled = spell && !lpUnit->IsHero() &&
                double(spell->GetManaCost()) * rpgUnitStats.GetSpellAddonManaBonusMultiplier() >
                    GetMapObjectServer()->GetCurrentMP();
        }
        if (feebled)
            lpUnit->SetFlag(UNIT_FEEBLED);
        else
            lpUnit->ResetFlag(UNIT_FEEBLED);
        return;
    }
    // Keep the existing NPC synchronization when f29 is inactive.
    if (mod && !lpUnit->IsHero())
    {
        if (lpUnit->HasSpellEffect(SPELL_ID_FEEBLEMIND) &&
            rpgUnitStats.rpgNAWWeaponType != RPGWST_MAGIC)
            lpUnit->SetFlag(UNIT_FEEBLED);
        else
            lpUnit->ResetFlag(UNIT_FEEBLED);
    }
}
bool CUnitServer::HasAISpellMana(int slot)
{
    auto*mod=ModRuntime::Current();
    if(!mod||!lpUnit||slot<0||slot>=8)return true;
    const bool naturalMana = mod->SpellAddon().Feature18() == 4;
    if(!naturalMana&&lpUnit->IsHero()&&!mod->CompanionSkillAI(*lpUnit))return true;
    auto*spell=GetSpell(slot);auto*owner=GetMapObjectServer();if(!spell||!owner)return true;
    ModSkills::Config config;
    if(mod->SkillConfig(spell,config))
        return (lpUnit->IsHero()&&!mod->CompanionSkillAI(*lpUnit)) ||
            ModSpells::HasMana(owner->GetCurrentMP(),config.Cost(spell->GetManaCost()));
    if(naturalMana)
        return rpgUnitStats.rpgNAWWeaponType==RPGWST_MAGIC ||
            !(double(spell->GetManaCost())*rpgUnitStats.GetSpellAddonManaBonusMultiplier()>owner->GetCurrentMP());
    if(lpUnit->IsHero()&&!mod->CompanionSkillAI(*lpUnit))return true;
    return ModSpells::HasMana(owner->GetCurrentMP(),ModSpells::ManaCost(spell->GetManaCost(),rpgUnitStats.GetManaBonusMultiplier()));
}
bool CUnitServer::CanCastSpell(CSpell *pSpell, bool bCheckRPG)
{
    if(auto*mod=ModRuntime::Current()){ModSkills::Config config;if(bCheckRPG&&mod->SkillConfig(pSpell,config))return config.allowNpc&&mod->SkillReady(*lpUnit,pSpell,config,true);}
    SyncNpcMagicState();
    // lets check if this unit can cast the spell
    if (pSpell && (NewCombat::Enabled() || lpUnit->IsHero()) && bCheckRPG &&
        !rpgUnitStats.CanCastSpell(pSpell->GetMagicSubtype(), pSpell->GetComplexity()))
        return false;
    if (lpUnit->CheckFlag(UNIT_FEEBLED))
        return false;
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! Attack execution code
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UseTrap()
{
    int nQItemIdx = curCommand.nQSpellNum;
    CItemQuick *pTrap = lpUnit->GetQItem(nQItemIdx);
    if (!pTrap || pTrap->GetQuickItemType() != IDB_TRAP)
    {
        ASSERT(0);
        return;
    }
    pTrap->AddRef();
    lpUnit->RemoveQItem(nQItemIdx);
    theWorldServer.SetupTrap(pTrap, lpUnit);
    pTrap->Release();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UsePotion(int nQSpellNum, CMapObject *pTarget, const CPlot3D &ptCastTo)
{
    CSpell *pSpell;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CItemQuick *pItem = lpUnit->GetQItem(nQSpellNum & 0x7fffffff);
    ASSERT(pItem && pItem->GetCount() > 0);
    if (!pItem || pItem->GetCount() == 0)
        return;
    pSpell = GetSpell(nQSpellNum);
    ASSERT(pSpell);
    if (!pSpell)
        return;
    if (CModPackage *mod = ModRuntime::Current())
        if (mod->CombatSetting("usePotionAcks"))
        {
            InformFailure(ACK_HERO_ACK_USE_POTION);
            theWorld.ReceiveDamage(lpUnit->GetID(), 0, HLDAMAGE_POTION);
        }
    pWS->CastSpell(pSpell, lpUnit, lpUnit->GetCP(), pTarget, ptCastTo);
    // reduce items count and remove if everything is spent
    pWS->ReduceQItemCount(lpUnit, pItem);
}
/////////////////////////////////////////////////////////////////////////////////////
namespace {
class ScopedRandomSpellPower {
public:
    ScopedRandomSpellPower(CSpell *spell, float limit, const SRPGUnitStats* caster, bool wand)
        : spell_(spell), original_(spell->GetPower()), active_(wand || caster || limit >= 0.0f)
    {
        if (wand) spell_->SetPower(spell_->WandPower());
        else if (caster) {
            const auto reading = ModSpells::Reading(*caster, *spell);
            const float roll = reading.error > 0 ? 100.f * rand() / (RAND_MAX + 1.f) : 100.f;
            spell_->SetPower(original_ * reading.Result(roll));
        } else if (active_)
        {
            const float roll = float(rand());
            spell_->SetPower(original_ +
                (roll - 16384.0f) * original_ * limit / 16384.0f);
        }
    }
    ~ScopedRandomSpellPower()
    {
        if (active_)
            spell_->SetPower(original_);
    }
private:
    CSpell *spell_;
    float original_;
    bool active_;
};
}

void CUnitServer::UseSpell()
{
    CPlot3D ptCastTo;
    SUnitCommand &cmd = curCommand;
    CMapObjectServer *pMOS = GetMapObjectServer();
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CSpell *pSpell;
    CItemQuick *pItem = 0;
    int nQSpellNum = cmd.nQSpellNum;

    // take spell either from wand or from spell
    if (nQSpellNum & 0x80000000)
    {
        pItem = GetSpellQuickItem(nQSpellNum);
        if (!pItem)
            return;
        pSpell = pItem->GetSpell(0);
    }
    else
        pSpell = lpUnit->GetQSpell(nQSpellNum);
    if (!pSpell)
        return;
    if(ModRuntime::Current()&&!pItem&&ModTactical::ObsoleteHeal(this,pSpell,cmd.pTarget)){cmd.nQSpellNum=-1;return;}
    // determine cast target
    if (cmd.pTarget.IsEmpty()) // cmd == UC_CASTPOINT )
        ptCastTo = cmd.ptTarget;
    else
        ptCastTo = cmd.pTarget->GetTargetCP();
    // Mana may have changed while the casting animation was running.
    if(ModRuntime::Current()&&!IsCastPossible(cmd)){cmd.nQSpellNum=-1;return;}
    // perform cast
    ASSERT(IsCastPossible(cmd)); // nQSpellNum, ptCastTo, cmd.cmd == UC_CASTPOINT ) )
    bool bDoCast = true;
    if (pItem)
    {
        if (pItem->GetMP() < pSpell->GetManaCost())
            bDoCast = false;
        else
            SpendItemMana(pItem, pSpell->GetManaCost());
    }
    else
    {
        auto* mod = ModRuntime::Current();
        ModSkills::Config manaSkill;
        const bool naturalMana = mod && mod->SpellAddon().Feature18() == 4 &&
            !mod->SkillConfig(pSpell,manaSkill);
        if (naturalMana ? rpgUnitStats.rpgNAWWeaponType != RPGWST_MAGIC
                        : (lpUnit->IsHero() || mod))
        {
            const float cost = pSpell->GetManaCost();
            const float multiplier = naturalMana
                ? rpgUnitStats.GetSpellAddonManaBonusMultiplier()
                : rpgUnitStats.GetManaBonusMultiplier();
            // «Железная воля»: пропущенные за чтение удары удешевили заклинание
            const float will = Talents::Has(rpgUnitStats, Talents::IronWill) ? talents.Cost(NewCombat::Current()) : 1;
            const float change = -cost * multiplier * will;
            if (naturalMana && !std::isfinite(change))
            {
                // Retail writes NaN for 0 * infinity. Preserve MP by the R36
                // decision, and bound the passive journal event to once / 5s.
                static bool logged = false;
                static DWORD lastLog = 0;
                const DWORD now = GetTickCount();
                if (!logged || DWORD(now - lastLog) >= 5000)
                {
                    logged = true;
                    lastLog = now;
                    GameJournal::Event("SPELL", "mana_nonfinite",
                        "unit=%d cost=%g mult=%g", lpUnit->GetID(),
                        double(cost), double(multiplier));
                }
            }
            else
            {
                GetMapObjectServer()->ChangeCurrentMP(change);
                AddUpdateMask(CMapObject::VLD_MASK_STATS);
            }
        }
    }
    if (bDoCast)
    {
        {
            const CModPackage *mod = ModRuntime::Current();
            ScopedRandomSpellPower randomPower(
                pSpell, NewCombat::Enabled() ? -1.f : (mod ? mod->MagicRandomLimit() : -1.f),
                NewCombat::Enabled() && !pItem ? &rpgUnitStats : nullptr,
                NewCombat::Enabled() && pItem && pItem->GetQuickItemType() == IDB_WAND);
            pWS->CastSpell(pSpell, lpUnit, lpUnit->GetCP(), cmd.pTarget, ptCastTo);
        }
        CombatFeed::ReadingFinished(lpUnit, reading, true);
        // produce some sound so enemies should know that you are doing something
        if (pSpell->GetMagicSchool() != RPGMS_SENSES)
            pWS->aiMap.marks.ProduceSoundFootstep(this, GetFSSoundNativeDetect() * AI_ATTACK_SOUND);
    }
    // mark spell as casted
    cmd.nQSpellNum = -1;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UseSkill(CMapObject *pTarget)
{
    if (!pTarget)
        return;
    SUnitCommand &cmd = curCommand;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    GameJournal::ObserveObject(pTarget, cmd.IsLoot()?"take":cmd.nQSpellNum==RPGMSKL_STEALING?"steal":"use");
    if (cmd.IsLoot())
    {
        if (pTarget->WhoAmI() != HPC_UNIT)
            return;
        if (lpUnit->GetOwner())
            theWorldServer.HooverUnit((CUnit *)pTarget, lpUnit->GetOwner());
        theWorldServer.RemoveMapObject(pTarget->GetID());
        // note, here pTarget does not exist anymore
        const auto *lootMod = ModRuntime::Current();
        if (!lootMod || !lootMod->CombatSetting("JMVSteals"))
            pWS->aiMap.marks.ProduceSoundFootstep(this, GetFSSoundNativeDetect() * AI_LOOT_SOUND);
        return;
    }
    // check chances to steal something
    float fpOurSkill, fpTargetSkill;
    ERPGManualSkills eSkill;
    if (cmd.nQSpellNum == RPGMSKL_STEALING)
        eSkill = RPGMSKL_SCIENCE; // RPGMSKL_STEALING;
    else if (cmd.nQSpellNum == RPGMSKL_SCIENCE)
        eSkill = RPGMSKL_SCIENCE;
    else if (cmd.nQSpellNum == RPGMSKL_TAME)
        return; // eSkill = RPGMSKL_TAME;
    else
        return;
    CUnit *pTargetUnit = 0;
    if (pTarget->WhoAmI() == HPC_UNIT)
        pTargetUnit = (CUnit *)pTarget;
    CModPackage *modPackage = ModRuntime::Current();
    const bool addonSteals = modPackage && modPackage->CombatSetting("JMVSteals");
    const bool onlyQuest = addonSteals && pTargetUnit &&
        pTargetUnit->GetOwner() == 0 && pTargetUnit->GetQuestItemsNum() > 0;
    const SRPGUserUnitStats& userStats = *GetUnit()->GetUserUnitStats();
    fpOurSkill = addonSteals ? float(ModStealing::ActorSkill(int(userStats.cDexterity),int(userStats.cManualSkills[eSkill])))
                            : rpgUnitStats.GetManualSkillLevel(eSkill, GetUnit());
    fpTargetSkill = 0;
    if (pTargetUnit)
        fpTargetSkill = ((CUnitServer *)pTargetUnit->GetUnitSpecific())
                            ->rpgUnitStats.GetManualSkillLevel(eSkill, pTargetUnit);
    aiLog << "Unit" << lpUnit->GetID() << " is using skill ";
    switch (cmd.nQSpellNum) // use this var instead of eSkill due to stealing=>science redefinition
    {
    case RPGMSKL_STEALING:
        aiLog << "stealing";
        break;
    case RPGMSKL_SCIENCE:
        aiLog << "science";
        break;
    case RPGMSKL_TAME:
        aiLog << "tame";
        break;
    default:
        aiLog << "unknown";
        break;
    }
    aiLog << " his_skill = " << fpOurSkill << " target_skill = " << fpTargetSkill << endl;

    if (cmd.nQSpellNum != RPGMSKL_SCIENCE && !onlyQuest && fpTargetSkill >= fpOurSkill)
    {
        // skill failed - not a fact in case
        pWS->fof.MakeDamage(GetUnit(), pTargetUnit, 10);
    }
    else
    {
        // skill succeded
        switch (
            cmd.nQSpellNum) // use this var instead of eSkill due to stealing=>science redefinition
        {
        case RPGMSKL_STEALING:
            if (pTargetUnit && pTargetUnit->GetOwner() == 0)
            {
                if (addonSteals)
                {
                    CPlayer* owner = GetUnit()->GetOwner();
                    CPlayerServer* playerServer = owner ? (CPlayerServer*)owner->GetPlayerSpecific() : nullptr;
                    if (!ModStealing::CanSteal(playerServer!=nullptr,playerServer&&playerServer->dangerState==WDS_COMBAT))
                    {
                        static unsigned refusalNotes=0;
                        if(refusalNotes++<16)EngineDiagnostics::Event("P02 steal refused actor=%d target=%d player=%d combat=%d",GetUnit()->GetID(),pTargetUnit->GetID(),playerServer?1:0,playerServer&&playerServer->dangerState==WDS_COMBAT?1:0);
                        InformFailure(ACK_HERO_REFUSE_NO_WAY_TO_ATTACK);
                        break;
                    }
                    // Transfer quest inventory separately, as the addon does.
                    if (pTargetUnit->GetQuestItemsNum() > 0)
                    {
                        if (CPlayer *pPlayer = GetUnit()->GetOwner())
                        {
                            CList<CItem *, CItem *> allItems;
                            CList<CItem *, CItem *> newItems;
                            CList<CSpell *, CSpell *> newSpells;
                            int ignoredMoney = 0;
                            pWS->pHoover->HooverAddon(
                                pWS, pTargetUnit, allItems, newItems,
                                newSpells, ignoredMoney, true);
                            CList<CItem *, CItem *> questItems;
                            for (POSITION pos = allItems.GetHeadPosition(); pos;)
                            {
                                POSITION current = pos;
                                CItem *item = allItems.GetNext(pos);
                                if (item && item->WhoAmI() == HPC_ITEM_QUEST)
                                {
                                    questItems.AddTail(item);
                                    allItems.RemoveAt(current);
                                }
                            }
                            if (!questItems.IsEmpty())
                            {
                                static unsigned questNotes=0;
                                if(questNotes++<16)EngineDiagnostics::Event("P02 quest transfer actor=%d target=%d count=%d remaining=%d skill=%g",GetUnit()->GetID(),pTargetUnit->GetID(),int(questItems.GetCount()),pTargetUnit->GetQuestItemsNum(),fpOurSkill);
                                pPlayer->AddItemsToHoover(questItems);
                            }
                            // Hoover already retained/detached every quest. No second random removal:
                            // that would steal an unrelated quick item after the quest list is empty.
                            for (POSITION pos = questItems.GetHeadPosition(); pos;)
                                questItems.GetNext(pos)->Release();
                            for (POSITION pos = allItems.GetHeadPosition(); pos;)
                                allItems.GetNext(pos)->Release();
                        }
                    }
                    bool bSuccess = false;
                    if (!onlyQuest && GetUnit()->GetOwner())
                        bSuccess = pWS->HooverUnitAddon(
                            pTargetUnit, GetUnit()->GetOwner(), this, false);
                    if (!bSuccess && !onlyQuest && GetUnit()->GetOwner())
                        InformFailure(ACK_HERO_NOTIFY_STEAL_EMPTY);
                    break;
                }

                // stealing success - some item transmission
                if (CItem *pSubj = pTargetUnit->RemoveRandomItem())
                {
                    aiLog << "Item has been stolen from" << endl;
                    if (CPlayer *pPlayer = GetUnit()->GetOwner())
                    {
                        CList<CItem *, CItem *> items;
                        items.AddHead(pSubj);
                        pPlayer->AddItemsToHoover(items);
                    }
                    pSubj->Release();
                }
                else
                {
                    bool bSuccess = false;
                    if (GetUnit()->GetOwner())
                    { CModPackage *mod=ModRuntime::Current(); if(mod&&mod->CombatSetting("JMVSteals"))bSuccess=pWS->HooverUnitAddon(pTargetUnit,GetUnit()->GetOwner(),this,false); else bSuccess=pWS->HooverUnit(pTargetUnit,GetUnit()->GetOwner()); }
                    if (!bSuccess && GetUnit()->GetOwner())
                        InformFailure(ACK_HERO_NOTIFY_STEAL_EMPTY);
                }
            }
            else
                ASSERT(0);
            break;
        case RPGMSKL_SCIENCE: {
            SRPGScienceStats tool;
            // item ID of tool is stored at nQSpellNum
            CItem *pTool = (CItem *)pWS->GetItemManager()->Find(cmd.dwParam);
            tool.dwKeyNumber = 0;
            tool.dwTools = RPGTOOL_HAND;
            tool.dwSkill = 0;
            if (pTool && pTool->IsTool())
                tool = pTool->GetTool();
            int quickScience = 0;
            if (addonSteals)
                for (DWORD slot = 0; slot < QI_MAX_ITEMS; ++slot)
                    if (CItemQuick *item = lpUnit->GetQItem(slot))
                        quickScience = Max(quickScience, int(item->GetSkillModifier(RPGMSKL_SCIENCE)));
            tool.dwSkill += Float2Int(fpOurSkill) + quickScience;
            const int journalActor = lpUnit->GetID(), journalTarget = pTarget->GetID();
            const bool journalApplied=pTarget->ApplyScience(tool, GetUnit());
            GameJournal::Event("COMBAT", "skill", "actor=%d target=%d skill=science result=%d", journalActor, journalTarget, journalApplied);
            if (!journalApplied)
                InformFailure(ACK_HERO_REFUSE_SCIENCE_FAILED);
        }
        break;
        case RPGMSKL_TAME:
            if (pTargetUnit)
            {
                CUnitServer *pTargetServer = (CUnitServer *)pTargetUnit->GetUnitSpecific();
                if (!pTargetServer->Tame(lpUnit, fpOurSkill))
                    InformFailure(ACK_HERO_REFUSE_TAME);
            }
            else
                ASSERT(0);
            break;
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! CONTINOUS spells in items
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::RebuildContinousSpellsList()
{
    POSITION pos, pos1;
    CList<CItem *, CItem *> items;
    CList<CSpell *, CSpell *> spells;

    lpUnit->GetAllItemsList((CGameBaseList &)items, (CGameBaseList &)spells);
    // remove inactive weapons from list
    CItemWeapon* current = lpUnit->GetCurrentQWeapon();
    const bool twoHanded = current && ModStats::IsTwohandedWeapon(current->GetWeaponType(),lpUnit);
    const int leftSlot = current && !twoHanded ? ModStats::LeftHand(*lpUnit) : -1;
    CItemWeapon* left = leftSlot >= 0 ? lpUnit->GetQWeapon(leftSlot) : nullptr;
    for (pos = items.GetHeadPosition(); pos;)
    {
        pos1 = pos;
        CItemWeapon *pWeapon = (CItemWeapon *)items.GetNext(pos);
        if (pWeapon->WhoAmI() == HPC_ITEM_WEAPON &&
            !ModItemSpells::KeepContinuousWeapon(pWeapon==current,current!=nullptr,twoHanded,pWeapon==left))
            items.RemoveAt(pos1);
    }
    // mark current spells as inactive
    for (pos = activeContSpells.GetHeadPosition(); pos;)
        activeContSpells.GetNext(pos).bIsUsed = false;
    // walk through items and mark already used items and create new
    for (pos = items.GetHeadPosition(); pos;)
    {
        CItem *pItem = items.GetNext(pos);
        CSpell *pSpell = nullptr;
        if (pItem)
            pSpell = pItem->GetSpell(0);
        if (!pSpell || !pSpell->IsItemContinuous())
            continue;
        bool bFound = false;
        for (pos1 = activeContSpells.GetHeadPosition(); pos1;)
        {
            SContSpellInfo &info = activeContSpells.GetNext(pos1);
            if (info.bIsUsed || info.pItem != pItem)
                continue;
            info.bIsUsed = true;
            bFound = true;
            break;
        }
        if (bFound)
            continue;
        SContSpellInfo &newInfo = activeContSpells.GetAt(
            activeContSpells.AddTail(SContSpellInfo()));
        newInfo.pItem = pItem;
        newInfo.bIsUsed = true;
    }
    // remove unused items with continous effect
    for (pos = activeContSpells.GetHeadPosition(); pos;)
    {
        pos1 = pos;
        if (!activeContSpells.GetNext(pos).bIsUsed)
            activeContSpells.RemoveAt(pos1);
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::UseContinousSpells()
{
    CWorldServer *pWS = ((CWorldServer *)GetWorld());
    bool bWasHealing = false;
    for (POSITION pos = activeContSpells.GetHeadPosition(); pos;)
    {
        SContSpellInfo &info = activeContSpells.GetNext(pos);
        if (info.nDelay > 0)
            info.nDelay--;
        else if (!info.pItem.IsEmpty())
        {
            CItem *pItem = info.pItem;
            CSpell *pSpell = pItem->GetSpell(0);
            if (ModRuntime::Current()?ModSpells::ItemCanCast(pItem->GetMP(),pSpell->GetManaCost()):pItem->GetMP()>pSpell->GetManaCost())
            {
                if ((pSpell->GetSubtypeID() >> 16) == SPELL_ID_HEALING)
                {
                    if (bWasHealing || lpUnit->GetHP() == lpUnit->GetMaxHP())
                        continue;
                    bWasHealing = true;
                }
                SpendItemMana(pItem, pSpell->GetManaCost());
                pWS->CastSpell(pSpell, lpUnit, lpUnit->GetCP(), lpUnit, lpUnit->GetCP(), true);
                info.nDelay = pSpell->GetDuration() - 3;
                if (info.nDelay <= 0)
                    info.nDelay = 8;
            }
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::SpendItemMana(CItem *pItem, float fpMana)
{
    ASSERT(pItem);
    if (!pItem)
        return;
    CWorldServer *pWS = ((CWorldServer *)GetWorld());

    pItem->ChangeCurrentMP(-fpMana);
    pWS->AddActiveItem(pItem);
    CPlayer *pPlayer = lpUnit->GetOwner();
    CItemSrcInfo *pInfo = (CItemSrcInfo *)pItem->GetUserData();
    if (pPlayer && pInfo)
    {
        CItem *pPItem = (CItem *)pPlayer->party.GetItemManager()->Find(pInfo->nSrcItemID);
        ASSERT(pPItem);
        if (pPItem)
        {
            pPItem->SetMP(pItem->GetMP());
            pPlayer->AddActiveItem(pPItem);
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////

bool CUnitServer::CanRequestWeaponSkill(int slot,CMapObject*target){
 auto*mod=ModRuntime::Current();auto*spell=slot>=0&&slot<int(lpUnit->GetSpellSlotCount())?GetSpell(slot):nullptr;ModSkills::Config config;
 return mod&&mod->TargetSkill(spell)&&mod->SkillConfig(spell,config)&&target&&target!=lpUnit&&target->WhoAmI()==HPC_UNIT&&!target->IsDead()&&(mod->PointSkill(spell)?static_cast<CUnit*>(target)->CanBeDamagedByAreaSpell():spell->IsValidTarget(lpUnit,static_cast<CUnit*>(target)))&&mod->SkillReady(*lpUnit,spell,config,true)&&GetMapObjectServer()&&config.Cost(spell->GetManaCost())<=GetMapObjectServer()->GetRPGStats()->ssMP.fpCurrent;
}
bool CUnitServer::TagWeaponSkill(int slot,CMapObject*target){
 if(slot<0||slot>=int(lpUnit->GetSpellSlotCount())||nextCommand.cmd!=UC_ATTACK||nextCommand.pTarget!=target)return false;
 nextCommand.dwParam=ModSkills::CommandTag|DWORD(slot);return true;
}
int CUnitServer::PrepareWeaponSkill(bool leftHand){
 if(curCommand.cmd!=UC_ATTACK)return 0;int slot=ModSkills::Slot(curCommand.dwParam);if(slot<0)return 0;
 auto*mod=ModRuntime::Current();if(!CanRequestWeaponSkill(slot,curCommand.pTarget)){InformFailure(ACK_HERO_REFUSE_CANT_CAST);return -1;}
 CSpell*spell=GetSpell(slot);ModSkills::Config config;if(!mod->SkillConfig(spell,config))return -1;
 const int hitSlot=ModPreparedAttack::HitSlot(leftHand,int(lpUnit->GetCurrentWeaponSlotIndex()),leftHand?mod->CustomLeft(*lpUnit):-1);
 auto*used=hitSlot>=0&&hitSlot<4?lpUnit->GetQWeapon(hitSlot):nullptr;if(!used||!config.Weapon(used->GetWeaponType()))return -1;
 auto*target=dynamic_cast<CUnitServer*>(static_cast<CUnit*>(curCommand.pTarget)->GetUnitSpecific());if(!target)return -1;
 bool cripple=!_stricmp(spell->GetPrototype()->szCodeName,"cripplinghit");
 if(cripple&&!mod->CanCripple(*target->GetUnit()))return -1;
 if(fabs(level1AP.fpToHit)<FLT_MAX)target->DetermineHit(&level1AP,lpUnit,config.accuracyBonus);
 if(config.scaleDamageWithMelee)level1AP.fpDamage*=config.damageMultiplier;
 if(cripple)mod->MarkSkillImpact(level1AP,ModSkills::ImpactCripple);
 if(!_stricmp(spell->GetPrototype()->szCodeName,"precisehit"))mod->MarkSkillImpact(level1AP,ModSkills::ImpactPreciseHit);
 if((!_stricmp(spell->GetPrototype()->szCodeName,"powerhit")||!_stricmp(spell->GetPrototype()->szCodeName,"test"))&&(used->GetWeaponType()==4||used->GetWeaponType()==14)){mod->MarkSkillImpact(level1AP,ModSkills::ImpactPowerHit);auto*visible=theWorld.GetUnit(lpUnit->GetID());if(visible)if(auto*glow=visible->FindPowerHitGlow(level1Command.nHitTime))glow->MarkPowerHitDelivered();}
 mod->StartSkillCooldown(*lpUnit,spell,config);curCommand.dwParam=0;
 GetMapObjectServer()->ChangeCurrentMP(-config.Cost(spell->GetManaCost()));return config.projectileCount;
}

bool CUnitServer::CanRequestPointSkill(int slot,const CPlot3D& point,bool release){
 auto*mod=ModRuntime::Current();auto*spell=slot>=0&&slot<int(lpUnit->GetSpellSlotCount())?GetSpell(slot):nullptr;ModSkills::Config config;
 if(!mod||!mod->PointSkill(spell)||!mod->SkillConfig(spell,config)||!mod->SkillReady(*lpUnit,spell,config,true)||!GetMapObjectServer())return false;
 if(!(lpUnit->GetOwner()!=nullptr||(!lpUnit->IsHero()&&config.allowNpc)))return false;
 return ModSpellIdentity::PointEligible(release,true,true,GetMapObjectServer()->GetRPGStats()->ssMP.fpCurrent,config.Cost(spell->GetManaCost()),GetCurrentWeaponRange(),distanceXY2(lpUnit->GetCP(),point),config.areaRadius);
}
bool CUnitServer::TagPointSkill(int slot){
 if(nextCommand.cmd!=UC_CASTPOINT||nextCommand.nQSpellNum!=slot||slot<0||slot>=16)return false;
 nextCommand.dwParam=ModSkills::CommandTag|DWORD(slot);return true;
}
BOOL CUnitServer::CreateCustomAttackPortion0(SRPGAttackPortion& ap){
 auto*mod=ModRuntime::Current();if(!mod)return FALSE;
 ap.Clear();float roll=float(ModCustomLower::CrtRoll(100));int slot=int(lpUnit->GetCurrentWeaponSlotIndex());auto*w=slot>=0&&slot<4?lpUnit->GetQWeapon(slot):nullptr;
 if(!w){memcpy(ap.fpAttacks,rpgUnitStats.fpNAWAttacks,sizeof(ap.fpAttacks));ap.nSkill=0;ap.fpToHit=rpgUnitStats.fpNAWToHit*(IsIDofPersonage(lpUnit->GetID())?1.f:theAIGeneralSettings.fAttackLevels[theSettings.nDifficultyLevel]);float sample=rpgUnitStats.fpNAWDamageRnd?float(random.Get(MINT(rpgUnitStats.fpNAWDamageRnd*100.f)))*.01f:0.f;ap.fpDamage=mod->ModifiedDamage(rpgUnitStats,*lpUnit,rpgUnitStats.fpNAWDamageMin+sample,roll,-1,false);}
 else {w->GetDamageDistribution(ap.fpAttacks);ap.nSkill=w->GetProficiencyClass();ap.fpToHit=2*ModNativeCrtRandom::Dice(static_cast<int>(RPG_CONST_X))-(RPG_CONST_X+1);ap.fpDamage=w->GetRandomDamage();int left=mod->CustomLeft(*lpUnit);float lo=mod->ModifiedDamage(rpgUnitStats,*lpUnit,w->GetDamageMin(),roll,left,false),hi=mod->ModifiedDamage(rpgUnitStats,*lpUnit,w->GetDamageMax(),roll,left,false);ap.fpDamage=random.GetFloat(lo,hi);}
 ap.hl=RPGHL_ALL;ap.bAreaEffect=FALSE;ap.fBackStabMultiplier=1;ap.bCalledShot=false;
 if(lpUnit->GetOwner()&&lpUnit->GetOwner()->bGod>=3)ap.MakeDeadlyAttack();
 mod->RememberCustomAttack0(rpgUnitStats,*lpUnit,ap,roll);return TRUE;
}

int CUnitServer::PrepareExplosiveShot(){
 if(curCommand.cmd!=UC_CASTPOINT)return 0;int slot=ModSkills::Slot(curCommand.dwParam);if(slot<0)return 0;
 if(!CanRequestPointSkill(slot,curCommand.ptTarget,true)){InformFailure(ACK_HERO_REFUSE_CANT_CAST);return -1;}
 auto*mod=ModRuntime::Current();auto*spell=GetSpell(slot);ModSkills::Config config;if(!mod->SkillConfig(spell,config))return -1;
 SRPGAttackPortion ap;bool created=mod->CombatSetting("JMVAttacks")?CreateCurrentWeaponAttackPortion(ap,FALSE,RPGHL_ALL,false,false):CreateCustomAttackPortion0(ap);if(!created){InformFailure(ACK_HERO_REFUSE_CANT_CAST);return -1;}
 if(config.scaleDamageWithMelee)ap.fpDamage*=config.damageMultiplier;
 ModSkills::ExplosiveDamage(ap);mod->ForgetAttack(ap);
 auto*world=static_cast<CWorldServer*>(GetWorld());
 auto*arrow=static_cast<CEffectArrowFigure*>(world->GetEffectManager()->CreateData(ETypeIDs(HPC_EFFECTARROWFIGURE)));if(!arrow)return -1;
 CPlot3D start=lpUnit->GetUnitHeadPosition();CPlot3D point=curCommand.ptTarget;point.z=world->GetSurfaceValue(point.x,point.y)+1;
 arrow->SetCP(start);arrow->SetTarget(-2);arrow->nAttackerID=lpUnit->GetID();arrow->bNewArrow=true;arrow->attackPortion=ap;
 arrow->SetExplosivePoint(point,config.areaRadius,world->GetSegmentTimeCounter());world->AddEffect(arrow);
 mod->StartSkillCooldown(*lpUnit,spell,config);curCommand.dwParam=0;GetMapObjectServer()->ChangeCurrentMP(-config.Cost(spell->GetManaCost()));return 1;
}

bool CUnitServer::PowerHitTrailActive(int hit,bool delivered,std::uintptr_t weaponToken){
 if(lpUnit->IsDead()||lpUnit->CheckFlag(UNIT_STUN)||bL1PlayingSuffer)return false;
 auto*weapon=lpUnit->GetCurrentQWeapon();if(!weapon||(weapon->GetWeaponType()!=4&&weapon->GetWeaponType()!=14))return false;
 if(delivered)return (L1IsFree()||L1IsIdle()||(L1IsAttacking()&&level1Command.nHitTime==hit))&&reinterpret_cast<std::uintptr_t>(weapon)==weaponToken;
 if(!L1IsAttacking()||level1Command.nHitTime!=hit)return false;
 int slot=ModSkills::Slot(curCommand.dwParam);if(slot<0||curCommand.cmd!=UC_ATTACK)return false;
 auto*spell=GetSpell(slot);if(!spell||!spell->GetPrototype())return false;
 const char*name=spell->GetPrototype()->szCodeName;
 return (!_stricmp(name,"powerhit")||!_stricmp(name,"test"))&&CanRequestWeaponSkill(slot,curCommand.pTarget);
}
void CUnitServer::StartPowerHitGlow(int now){
 int hit=level1Command.nHitTime;if(now>=hit-1||hit-now>120||!PowerHitTrailActive(hit,false,0))return;
 auto*carrier=theWorld.GetUnit(lpUnit->GetID());auto*manager=static_cast<CParticleManager*>(theWorld.GetParticleManager());
 if(!carrier||!manager||carrier->FindPowerHitGlow(hit))return;
 auto*particle=manager->CreateParticleSystem(PTID_LIGHTNINGBLAST);if(!particle)return;
 particle->ConfigurePowerHit(carrier,CPlot3D(0,0,0),CPlot3D(0,0,0),hit);
 particle->SetPowerHitWindup(hit-now,reinterpret_cast<std::uintptr_t>(lpUnit->GetCurrentQWeapon()));
}
void CUnitServer::PowerHitFeedback(CUnit*attacker,float beforeHp){
 if(beforeHp<=GetMapObjectServer()->GetRPGStats()->ssHP.fpCurrent)return;
 CPlot3D direction=lpUnit->GetCP()-attacker->GetCP();direction.z=0;float length=sqrtf(direction.x*direction.x+direction.y*direction.y);
 if(length>.001f)direction*=1/length;else direction=CPlot3D(1,0,0);
 auto*visible=theWorld.GetUnit(lpUnit->GetID());CPlot3D point=visible?visible->GetCP():lpUnit->GetCP();
 float radius=(std::max)(.2f,(std::min)(.8f,lpUnit->bv.fpRadius));point-=direction*(radius*.6f);point.z+=radius;
 if(auto*manager=static_cast<CParticleManager*>(theWorld.GetParticleManager()))if(auto*p=manager->CreateParticleSystem(PTID_SMOKE))p->ConfigurePowerHit(nullptr,point,direction,-1);
 if(auto*sound=theWorld.GetSoundManager())sound->BeginFX("skills\\powerhit\\1.wav",8000,point,5,25,FALSE);
 if(lpUnit->IsDead()||GetMapObjectServer()->IsDead()||lpUnit->CheckFlag(UNIT_STUN)||bL1PlayingSuffer||eL1State==UL1_SPECIAL||eL1State==UL1_SPECIAL_CYCLE||nL1SufferDirection<0)return;
 int directionCode=nL1SufferDirection;SL0AnimationSeq animation;animation.Clear();GetSufferAnimation(animation,directionCode,false,false);
 const SADEntry*best=nullptr;int score=-1;DWORD pose=GetPoseAnimationMask(currentPose),weapons=GetAnimationWeaponMask();
 if(animation.IsEmpty())for(DWORD i=0;;++i){auto*entry=lpUnit->GetAnimationEntryByIndex(i);if(!entry)break;
  if(!entry->pszAnimationName[0]||entry->dwEntryIndex!=i||entry->GetAction()!=ADB_ACTION_SUFFER||entry->GetStage()!=ADB_STAGE_UNIQUE||!entry->dwAnimationLength||(entry->dwFlags&ADB_MODIFIER_ACTION_STAY)!=ADB_MODIFIER_ACTION_STAY)continue;
  DWORD state=entry->GetState();if(state!=pose&&!((pose==ADB_STATE_NEUTRAL||pose==ADB_STATE_ATTACK)&&(state==ADB_STATE_NEUTRAL||state==ADB_STATE_ATTACK)))continue;
  int value=(state==pose?4:0)+((entry->GetWeapons()&weapons)==weapons?2:0)+((entry->dwFlags&ADB_MODIFIER_DIRECTION2_MASK)==(DWORD(directionCode)&ADB_MODIFIER_DIRECTION2_MASK)?1:0);
  if(value>score&&GetAnimationLength(i)>0){best=entry;score=value;}
 }
 if(animation.IsEmpty()&&!best)return;
 bool active=L1IsAttacking(),waiting=L1IsIdle()&&curCommand.cmd==UC_ATTACK;
 if(active||waiting){if(active)L1CancelAttack(true);LcCancelCommand();L1StartIdle();}
 nL1SufferDirection=directionCode;powerHitSuffer=best;L1StartSuffer();powerHitSuffer=nullptr;
}

bool CUnitServer::CanRequestAISkill(int slot,CUnit*target){
 auto*mod=ModRuntime::Current();auto*spell=slot>=0&&slot<int(lpUnit->GetSpellSlotCount())?GetSpell(slot):nullptr;ModSkills::Config config;
 if(!mod||!mod->SkillConfig(spell,config)||!config.allowNpc||(lpUnit->IsHero()&&!mod->CompanionSkillAI(*lpUnit))||!target||target==lpUnit||target->IsDead()||!spell->IsValidTarget(lpUnit,target)||!mod->SkillReady(*lpUnit,spell,config,true)||!GetMapObjectServer())return false;
 return config.Cost(spell->GetManaCost())<=GetMapObjectServer()->GetRPGStats()->ssMP.fpCurrent+.0001f;
}
bool CUnitServer::HasAISkillCommand(int slot,CUnit*target){for(auto*cmd:{&curCommand,&nextCommand})if(ModSkills::Slot(cmd->dwParam)==slot&&((cmd->cmd==UC_ATTACK&&cmd->pTarget==target)||cmd->cmd==UC_CASTPOINT))return true;return false;}
bool CUnitServer::TagAISkill(int slot,CUnit*target){
 auto*mod=ModRuntime::Current();if(!mod||slot<0||slot>=int(lpUnit->GetSpellSlotCount()))return false;
 for(auto*cmd:{&nextCommand,&curCommand})if(cmd->cmd==UC_ATTACK&&cmd->pTarget==target){cmd->dwParam=ModSkills::CommandTag|DWORD(slot);
  if(mod->PointSkill(GetSpell(slot))){cmd->cmd=UC_CASTPOINT;cmd->nQSpellNum=slot;cmd->ptTarget=target->GetCP();cmd->pTarget=nullptr;cmd->bUsePoint=false;}return true;
 }return false;
}
