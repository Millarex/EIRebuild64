#include "StdAfx.h"
#include "UnitServer.h"
#include "../Encounters/ModFinalGolem.h"
#include "../Encounters/ModGolemReflect.h"
#include "../Encounters/ModCurseEncounter.h"
#include "../Modding/ModPackage.h"
#include "../Magic/ModSpellRules.h"
#include "../Combat/ModCombat.h"
#include "../Combat/ModConditionalCombat.h"
#include "../Combat/CombatFeed.h"
#include "../Combat/NewCombatRules.h"
#include "../Rpg/Talents.h"
#include "../Rpg/ModStatRules.h"
#include "../Scripting/ModScriptMotion.h"
#include "../AI/ModChase.h"
#include <cctype>
#include <cmath>
#include <functional>
#include <string>
#include "../Players/PlayerServer.h"
#include "../Math/RandomGen.h"
#include "../UI/Console.h"
#include "../Modding/ModMessages.h"
// CUnitServer: урон, попадания и лечение.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
static ostream &aiLog = NConsole::ai;
/////////////////////////////////////////////////////////////////////////////////////
// !!! DAMAGE, processing of some actions concerning health of unit
/////////////////////////////////////////////////////////////////////////////////////
// перебрать всех друзей из units и если они видят pTest, то pEnemy становится также им
// виден и к тому же становится их врагом
void CUnitServer::MakeNewEnemies(CMapObjectPtrList &units, CUnit *pTest, CUnit *pEnemy)
{
    int nCurrentPlayer, nOtherPlayer;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CFofTracker &fof = ((CWorldServer *)lpUnit->GetWorld())->fof;
    nCurrentPlayer = lpUnit->GetPlayerNum();

    for (POSITION pos = units.GetHeadPosition(); pos;)
    {
        CUnit *pBrother = units.GetNext(pos);
        nOtherPlayer = pBrother->GetPlayerNum();
        if (fof.IsPlayerAlly(nOtherPlayer, nCurrentPlayer))
        {
            // прочувствуем кого видит наш брат
            CUnitServer *pBr = (CUnitServer *)pBrother->lpUnitSpecific;
            pBrother->SetFlag(UNIT_LOOKATALLIES);
            CAIUnitEnvironment &brotherEnv = pBr->logic.environment;
            pWS->aiMap.marks.Feel(pBr, brotherEnv);
            // если он видел pTest, то он поимел нового врага
            if (brotherEnv.visibleUnits.Find(pTest))
            {
                if (!brotherEnv.visibleUnits.Find(pEnemy))
                {
                    brotherEnv.visibleUnits.AddTail(pEnemy);
                    aiLog << "Unit " << pBrother->GetID()
                          << " has seen murder and is forced to see unit " << pEnemy->GetID()
                          << endl;
                }
                pWS->fof.MakeDamage(pEnemy, pBrother, 10);
            }
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// переберем всех ближайших друзей, если кто-либо из них видел в этот момент того кого
// атаковали или того кто атаковал, то они становятся врагами pAttacker`a
void CUnitServer::AlarmEverybodyWhoSawDeath(CUnit *pAttacker)
{
    if (!pAttacker || pAttacker->WhoAmI() != HPC_UNIT)
        return;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CMapObjectPtrList &nearUnits =
        *logic.GetUnitsList(); // using nearUnits from logic, this is reasonable and fast
    CUnitServer *pAttackerS = (CUnitServer *)pAttacker->GetUnitSpecific();

    // все кто видел жертву
    MakeNewEnemies(logic.GetUnitsList()[0], GetUnit(), pAttacker);
    // все кто видел атакера
    MakeNewEnemies(pAttackerS->logic.GetUnitsList()[0], pAttacker, pAttacker);
}
/////////////////////////////////////////////////////////////////////////////////////
namespace {
std::string GenocideMobName(const CString& mobFile){
 std::string name=(LPCSTR)mobFile;
 const auto slash=name.find_last_of("\\/");
 if(slash!=std::string::npos)name.erase(0,slash+1);
 const auto extension=name.find_last_of('.');
 if(extension!=std::string::npos)name.erase(extension);
 for(char& c:name)c=char(std::tolower(static_cast<unsigned char>(c)));
 return name;
}
void TrackGenocidePlayerKill(CWorldServer& world,CUnit& victim,CUnit* attacker){
 auto* mod=ModRuntime::Current();
 if(!mod||!mod->CombatSetting("JMVGenocidePlayerKillTracking")||!attacker)return;
 CPlayer* player=world.GetPlayer(0);
 if(!player||attacker->GetOwner()!=player||victim.GetOwner())return;
 const std::string mobName=GenocideMobName(world.szMobFileName);
 ModGenocideConfig config;
 if(mobName.empty()||!mod->GenocideMapConfig(mobName.c_str(),config))return;
 if(victim.IsInvalid())return;
 const std::string counter="jmv.genocide.kills."+config.resultVar;
 float stored=player->party.vars.GetVar(counter.c_str());
 if(!(stored>=0))stored=0;
 if(stored>config.population)stored=float(config.population);
 const int oldKills=int(stored);
 const int kills=oldKills<config.population?oldKills+1:config.population;
 player->party.vars.SetVar(counter.c_str(),float(kills));
 const float previous=player->party.vars.GetVar(config.resultVar.c_str());
 const int oldStage=previous>=2?2:previous>=1?1:0;
 const int stage=kills*100>=config.population*config.stageTwoPercent?2:
   kills*100>=config.population*config.stageOnePercent?1:0;
 if(stage>oldStage)player->party.vars.SetVar(config.resultVar.c_str(),float(stage));
 const int newStage=(std::max)(stage,oldStage);
 static const char* const messages[]={
  "\xC2\xE5\xEB\xE8\xEA\xE8\xE5\x20\xF1\xE8\xEB\xFB\x20\xF7\xF3\xFE\xF2\x20\xEA\xF0\xEE\xE2\xFC\x20\xED\xE0\x20\xE2\xE0\xF8\xE8\xF5\x20\xF0\xF3\xEA\xE0\xF5",
  "\xC2\xE5\xEB\xE8\xEA\xE8\xE5\x20\xF1\xE8\xEB\xFB\x20\xE2\xEE\xE7\xEC\xF3\xF9\xE5\xED\xFB\x20\xE2\xE0\xF8\xE5\xE9\x20\xEA\xF0\xEE\xE2\xEE\xE6\xE0\xE4\xED\xEE\xF1\xF2\xFC\xFE"
 };
 const std::string messageKey="jmv.genocide.msg."+config.resultVar;
 const float announced=player->party.vars.GetVar(messageKey.c_str());
 const int announcedStage=announced>=2?2:announced>=1?1:0;
 for(int next=announcedStage+1;next<=newStage;++next){
  if(ModMessages::Show(messages[next-1]))break;
  player->party.vars.SetVar(messageKey.c_str(),float(next));
 }
}
}
void CUnitServer::TakeDamage(CUnit *pAttacker, BOOL bAreaSpell)
{
    if (pAttacker && pAttacker != lpUnit) detourRetry.Hit();
    StopAnimationLoop();
    const bool wasDead = lpUnit->IsDead() != FALSE;
    CPlot3D ptDamageFrom;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    switch (lpUnit->GetTypeID())
    {
    case MOTID_HUMAN:
    case MOTID_MONSTER:
    case MOTID_ANIMAL:
    case MOTID_TREE:
    case MOTID_BUILDING:
        break;
    default:
        ASSERT(0);
        lpUnit->Invalidate();
        return;
    }
    // определим степень повреждения героя
    if (((CMapObjectServer *)lpUnit->GetMapObjectSpecific())->IsDead())
    {
        // say ack
        if (pAttacker)
        {
            if (pAttacker->IsHero())
                ((CUnitServer *)pAttacker->GetUnitSpecific())
                    ->InformFailure(ACK_UNIT_BECOME_KILLER);
            else if (lpUnit->IsHero())
                ((CUnitServer *)pAttacker->GetUnitSpecific())
                    ->acknowledgements.SayAck(AI_ACK_KILLED);
        }
        //
        AlarmEverybodyWhoSawDeath(pAttacker);
        // this boy is done
        lpUnit->RemoveAllSpellEffects();

        LowSetDead(true);
        //
        aiLog << "Unit " << lpUnit->GetID() << " damaged to death" << endl;
        // play last animation
        SL0AnimationSeq suffer;
        GetSufferAnimation(suffer, CalcSufferDirection(pAttacker, bAreaSpell), true, false);
        L0FreezeMovement(false);
        L0Freeze(false);
        L1StartSpecial(suffer);
        pWS->aiMap.marks.RemoveFootSteps(this);

        CPlayer *pPlayer = lpUnit->GetOwner();
        if (pPlayer)
        {
            // some lpUnit allies should see his corpse
            CUnitPtrHashIterator unitIter;
            CUnit *pAlly = unitIter.GetFirst(&pPlayer->unitsUnderControl);
            while (pAlly && pAlly == lpUnit)
                pAlly = unitIter.GetNext();
            if (pAlly)
                ((CUnitServer *)pAlly->GetUnitSpecific())
                    ->logic.environment.SeeNewCorpse(pAlly, lpUnit);

        }
        if (!wasDead)
            TrackGenocidePlayerKill(*pWS, *lpUnit, pAttacker);
        return;
    }
    UseArmorSpells(false);
    // modify friend or foe information
    if (pAttacker)
    {
        if (pAttacker->WhoAmI() == HPC_UNIT)
            pWS->fof.MakeDamage(pAttacker, lpUnit, 10); // 10 - amount of damage
    }
    //
    logic.TakeDamage(pAttacker);
    lpUnit->SetFlag(UNIT_RECALCENEMY);
    RecalcEnemy();
    L1NeedPlaySuffer(CalcSufferDirection(pAttacker, bAreaSpell));
}
/////////////////////////////////////////////////////////////////////////////////////
// Новый бой: один бросок с выравниванием по долгу бьющего. Правила: Combat/NewCombat.h.
bool CUnitServer::DetermineNewHit(SRPGAttackPortion &portion, NewCombat::Strike &strike, CUnit *pAttacker, float bonus,
                                  CombatFeed::RollScope &observed)
{
    // Насторожённого врасплох не застать.
    if (IsAggressive())
        strike.backstab = false;
    if (!strike.backstab)
        portion.fBackStabMultiplier = 1;
    strike.accuracyBonus = bonus;
    const auto rules = NewCombat::Current();
    const auto target = NewCombat::TargetOf(rules, *this);
    // Стрела помнит долг на миг выстрела, а считается он на миг попадания.
    auto *striker = pAttacker ? dynamic_cast<CUnitServer *>(pAttacker->GetUnitSpecific()) : nullptr;
    const unsigned now = theWorldServer.GetSegmentTimeCounter();
    strike.debt = striker ? striker->hitDebt.Now(now) : 0;
    const float usual = NewCombat::HitChance(rules, strike.accuracy + bonus, target.dodge, strike.part, strike.aimed, strike.backstab);
    const float chance = NewCombat::HitChance(rules, strike, target, strike.part);
    const float roll = random.GetFloat(0, 100);
    const bool hit = roll < chance;
    if (striker && !strike.backstab)
        striker->hitDebt.Settle(now, usual, hit);
    observed.Modern(strike.accuracy, bonus, strike.aimed ? NewCombat::PartPenalty(rules, strike.part) : 0, target.dodge,
                    chance - usual, chance, roll);
    strike.glance = hit ? 1 : NewCombat::GlanceShare(rules);
    portion.fpToHit = strike.glance > 0 ? FLT_MAX : -FLT_MAX;
    if (!hit && Talents::Has(rpgUnitStats, Talents::Moment)) // «Лови момент»: враг ударил вскользь или промахнулся
        talents.moment = Talents::State::After(theWorldServer.GetSegmentTimeCounter(), Talents::kReadySeconds);
    return strike.glance > 0;
}
/////////////////////////////////////////////////////////////////////////////////////
// warning, non magic attack will be modified by this function, use with care
bool CUnitServer::DetermineHit(SRPGAttackPortion *pAttackPortion, CUnit *pAttacker,float accuracyBonus)
{
    ASSERT(fabs(pAttackPortion->fpToHit) < FLT_MAX);
    CombatFeed::RollScope observedRoll(pAttacker, lpUnit);
    if (auto *owner = ModRuntime::Current())
        if (NewCombat::Strike *strike = owner->StrikeOf(*pAttackPortion))
            return DetermineNewHit(*pAttackPortion, *strike, pAttacker, Max(0.f, accuracyBonus), observedRoll);
    float fToHit = FLT_MAX;
    bool bMagicAttack = pAttackPortion->IsMagicAttack();
    if(auto* owner=ModRuntime::Current();owner&&!owner->CombatSetting("JMVAttacks")&&owner->CombatSetting("JMVShit"))
        if(owner->CustomCriticalHit(*pAttackPortion))bMagicAttack=false;
    auto*mod=ModRuntime::Current();
    const bool conditional=mod&&ModConditionalCombat::Fallback(mod->CombatSetting("JMVShit")!=0,mod->CombatSetting("JMVAttacks")!=0);
    if(mod){auto weapon=mod->AttackWeapon(*pAttackPortion);if(weapon&&(weapon->GetWeaponType()==RPGWST_HANDS3||weapon->GetWeaponType()==RPGWST_HANDS7))bMagicAttack=false;}
    if (!bMagicAttack)
    {
        // if unit is in aggressive mode then backstab is failed
        if (IsAggressive())
            pAttackPortion->fBackStabMultiplier = 1;
        if (pAttacker)
            fToHit = GetToHit(static_cast<CUnitServer *>(pAttacker->GetUnitSpecific()),
                              pAttackPortion->fBackStabMultiplier > 1);
        // Пенальти за избранный удар - 10, при ударе в голову - 25
        const float fBeforePlace = fToHit;
        if (pAttackPortion->bCalledShot)
        {
            if(mod&&(conditional||mod->CombatSetting("JMVAttacks")))fToHit=ModConditionalCombat::Location(fToHit,mod->HitLocationModifier(int(pAttackPortion->hl)));
            else if (pAttackPortion->hl == RPGHL_HEAD)
                fToHit = Max(0.0f, fToHit - 25.0f);
            else if (pAttackPortion->hl != RPGHL_BODY)
                fToHit = Max(0.0f, fToHit - 10.0f);
        }
        observedRoll.Place(fBeforePlace, fToHit);
    }
    //
    if(!bMagicAttack)fToHit+=Max(0.f,accuracyBonus);
    SAttackParams apDefender;
    if(conditional)mod->ConditionalAttackParams(rpgUnitStats,*lpUnit,apDefender,false);else GetAttackParams(apDefender);
    //
    if (pAttackPortion->fBackStabMultiplier > 1)
        apDefender.nDefense = 0;
    //
    const float fObservedScore = fToHit;
    if (fToHit >= apDefender.nDefense)
        fToHit = FLT_MAX;
    else
        fToHit = -FLT_MAX;
    float observedAvoidance=0;bool observedAvoidable=false,observedAvoided=false;
    if(mod&&(conditional||mod->CombatSetting("JMVAttacks"))){
        float avoidance=0;bool avoid=false,stun=false;
        const auto&effects=lpUnit->GetSpellEffects();for(int i=0;i<effects.GetSize();++i){const auto&e=effects[i];if(e.nSpellID==SPELL_ID_STUN)stun=true;if(e.nSpellID==SPELL_ID_SHRINK){avoid=true;avoidance=Max(avoidance,e.fpPower);}}
        // The shared predicate retains the unconditional native CRT draw.
        if(ModConditionalCombat::Avoidance(avoid,avoidance,pAttackPortion->fBackStabMultiplier,stun,[](){return float((rand()*100/RAND_MAX)%100);})){fToHit=-FLT_MAX;observedAvoided=true;rpgUnitStats.bFlags|=RPGSTAT_SHOWHPFLY|RPGSTAT_PARRY;if(auto*sound=theWorld.GetSoundManager())sound->BeginFX("weapons\\miss.wav",1000,lpUnit->GetCP(),8,40,FALSE);}
        observedAvoidance=avoidance;observedAvoidable=avoid&&!stun&&pAttackPortion->fBackStabMultiplier<=1;
    }
    observedRoll.Finish(bMagicAttack, Max(0.f,accuracyBonus), fObservedScore, apDefender.nDefense,
                        observedAvoidance, observedAvoidable, observedAvoided);
    pAttackPortion->fpToHit = fToHit; // store new 'to-hit' value in the attack portion
    return fToHit > 0;
}
/////////////////////////////////////////////////////////////////////////////////////
// warning, non magic attack will be modified by this function, use with care
bool CUnitServer::ApplyDirectDamage(float amount, CUnit *attacker)
{
    if (!ModInvincible::UnitValid(lpUnit, true) || !std::isfinite(amount) || amount <= 0 ||
        (ModInvincible::Mask(lpUnit) & ModInvincible::Direct)) return false;
    auto* common = GetMapObjectServer()->GetRPGStats();
    const float before = common->ssHP.fpCurrent, maximum = common->ssHP.fpMax;
    if (!std::isfinite(before) || !std::isfinite(maximum) || maximum <= 0) return false;
    const auto* owner = lpUnit->GetOwner();
    const auto publish = [&]() {
        rpgUnitStats.bFlags |= RPGSTAT_SHOWHPFLY;
        AddUpdateMask(CMapObject::VLD_MASK_STATS);
        AddUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);
    };
    const auto finishDeath = [&]() {
        for (auto& limb : rpgUnitStats.hls)
            if (limb.state >= RPGALS_CRIPPLED && limb.state <= RPGALS_ACTIVE) limb.fpHP = 0;
        common->ssHP.fpCurrent = 0;
        publish();
        // Native finalizer: death/AI/corpse/animation, no attack or resistance reroll.
        const bool wasDead = lpUnit->IsDead() != FALSE;
        TakeDamage(attacker, FALSE);
        common->ssHP.fpCurrent = 0;
        if (!wasDead && lpUnit->IsDead() && !owner) RewardKill(attacker);
        return lpUnit->IsDead() != FALSE;
    };
    // A preceding native contact can leave a live actor with zero HP.
    if (before <= 0) return owner && owner->bGod >= 2 ? false : finishDeath();
    float saved[RPG_NUM_HIT_LOCATIONS];
    int active = 0;
    for (unsigned i = 0; i < RPG_NUM_HIT_LOCATIONS; ++i) {
        const auto& limb = rpgUnitStats.hls[i];
        if (limb.state < RPGALS_NOTUSED || limb.state > RPGALS_ACTIVE) return false;
        saved[i] = limb.fpHP;
        // Unused golem parts may contain uninitialised weights, ignored by CollectHP.
        if (limb.state == RPGALS_NOTUSED) continue;
        if (!std::isfinite(limb.fpHP) || !std::isfinite(limb.fpMaxHP) || !std::isfinite(limb.fpVitality)) return false;
        if (limb.fpMaxHP > 0 && limb.fpHP > 0 && limb.fpVitality > 0) ++active;
    }
    if (!active) return false;
    float target = (std::fmax)(0.f, before - amount);
    if (target == 0 && owner && owner->bGod >= 2) target = (std::min)(before, 1.f);
    const float initial = rpgUnitStats.CollectHP(maximum);
    if (!std::isfinite(initial) || initial < target - .001f) return false;
    float low = 0, high = 1;
    for (int iteration = 0; iteration < 24; ++iteration) {
        const float fraction = (low + high) * .5f;
        for (unsigned i = 0; i < RPG_NUM_HIT_LOCATIONS; ++i) {
            auto& limb = rpgUnitStats.hls[i];
            if (limb.state >= RPGALS_CRIPPLED && limb.fpMaxHP > 0 && limb.fpVitality > 0)
                limb.fpHP = saved[i] * (1 - fraction);
        }
        if (rpgUnitStats.CollectHP(maximum) > target) low = fraction;
        else high = fraction;
    }
    const float actual = rpgUnitStats.CollectHP(maximum);
    if (!std::isfinite(actual) || std::abs(actual - target) > (std::fmax)(.001f, maximum * .000002f)) {
        for (unsigned i = 0; i < RPG_NUM_HIT_LOCATIONS; ++i) rpgUnitStats.hls[i].fpHP = saved[i];
        return false;
    }
    common->ssHP.fpCurrent = target;
    publish();
    GameJournal::ObserveDamage(attacker, lpUnit, before - target, 1, -1);
    CombatFeed::ReportDirect(lpUnit, before, target, maximum, attacker, attacker ? u8"жатва" : "");
    if (target == 0) return finishDeath();
    if (attacker) TakeDamage(attacker, FALSE);
    return true;
}
BOOL CUnitServer::ProcessCustomAttackPortion(SRPGAttackPortion *portion,CUnit *attacker,CUnit *experience)
{
    auto *mod=ModRuntime::Current();
    bool inherited=mod&&ModConditionalCombat::DownstreamFallback(
        mod->CombatSetting("JMVShit")!=0,mod->CombatSetting("JMVAttacks")!=0,
        ModConditionalCombat::DamageCall::DirectCustom);
    std::function<void()> after;
    const BOOL result=ProcessAttackPortionOwned(portion,attacker,experience,inherited,true,after);
    if(after)after();
    return result;
}
BOOL CUnitServer::ProcessAttackPortion(SRPGAttackPortion *portion,CUnit *attacker,CUnit *experience)
{
    auto *mod=ModRuntime::Current();
    bool inherited=mod&&ModConditionalCombat::DownstreamFallback(
        mod->CombatSetting("JMVShit")!=0,mod->CombatSetting("JMVAttacks")!=0,
        ModConditionalCombat::DamageCall::RecipientVirtual);
    std::function<void()> after;
    const BOOL result=ProcessAttackPortionOwned(portion,attacker,experience,inherited,false,after);
    if(after)after(); // ответ второй рукой, «Жатва» и оглушение идут после удара, у каждого своя запись в журнале
    return result;
}
BOOL CUnitServer::ProcessAttackPortionOwned(SRPGAttackPortion *lpAttackPortion,CUnit *pAttacker,
                                          CUnit *pExpDest,bool inheritedDefense,bool explicitCustom,
                                          std::function<void()> &afterStrike)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    auto reflection=ModGolemReflect::Begin(lpUnit,ModAttackEvents::AuthorScope::Resolve(*lpAttackPortion,lpUnit,pAttacker),*lpAttackPortion);
    int skillImpact=ModRuntime::Current()?ModRuntime::Current()->TakeSkillImpact(*lpAttackPortion):0;
    float beforeSkillHp=GetMapObjectServer()->GetRPGStats()->ssHP.fpCurrent;
    const auto deliveredAttack = ModAttackEvents::Begin(*lpAttackPortion,pAttacker,lpUnit,beforeSkillHp);
    const auto completeAttack = [&](BOOL result) {
        if(deliveredAttack.valid)ModCurseEncounter::Contact(deliveredAttack.attacker,lpUnit);
        ModAttackEvents::Complete(*pWS,deliveredAttack,GetMapObjectServer()->GetCurrentHP());
        ModFinalGolem::MeleeDelivered(deliveredAttack.attacker,lpUnit,*lpAttackPortion);
        ModGolemReflect::Complete(reflection);
        return result;
    };
    CUnit* policyAuthor = ModAttackEvents::AuthorScope::Resolve(*lpAttackPortion, lpUnit, pAttacker);
    const bool chaseBlocked = ModChase::Block(*pWS, lpUnit, policyAuthor, *lpAttackPortion);
    ModInvincible::ScopedChannels protectedChannels(*lpAttackPortion, ModInvincible::Mask(lpUnit) & 0x7f, chaseBlocked);
    ModCurseEncounter::DamageScope curseDamage(lpUnit,policyAuthor,*lpAttackPortion);
    int journalCritical = -1;
    CombatFeed::StrikeScope observed(lpUnit, pAttacker ? pAttacker : policyAuthor, *lpAttackPortion, skillImpact != 0);
    BOOL bWasCorpse = GetUnit()->IsDead();
    bool bHadOwner = GetUnit()->GetOwner() != 0;
    //
    // if ToHit is not initiated then calc it
    if (fabs(lpAttackPortion->fpToHit) < FLT_MAX)
        DetermineHit(lpAttackPortion, pAttacker);
    observed.TakeRoll();
    // И у промаха: иначе журнал не знал, чем били, и рисовал другой значок.
    if (auto* owner = ModRuntime::Current())
        observed.Weapon(owner->AttackWeapon(*lpAttackPortion).get(), owner->AttackIsLeft(*lpAttackPortion));
    //
    if (!bWasCorpse)
    {
        pWS->AddObjectToActiveSet(GetUnit());
        if (pAttacker)
            aiLog << "Unit " << lpUnit->GetID() << " was attacked by " << pAttacker->GetID();
        else
            aiLog << "Unit " << lpUnit->GetID() << " was attacked by xz";
        aiLog << " skill=" << lpAttackPortion->fpToHit << " damage=" << lpAttackPortion->fpDamage;
        if (lpAttackPortion->fBackStabMultiplier > 1.0f)
            aiLog << " backstab with power=" << lpAttackPortion->fBackStabMultiplier;
        if (lpAttackPortion->bCalledShot)
            aiLog << " called shot";
        aiLog << " destHL=";
        switch (lpAttackPortion->hl)
        {
        case RPGHL_HEAD:
            aiLog << "Head!";
            break;
        case RPGHL_BODY:
            aiLog << "Body";
            break;
        case RPGHL_LHAND:
            aiLog << "LHand";
            break;
        case RPGHL_RHAND:
            aiLog << "RHand";
            break;
        case RPGHL_LLEG:
            aiLog << "LLeg";
            break;
        case RPGHL_RLEG:
            aiLog << "RLeg";
            break;
        case RPGHL_ALL:
            aiLog << "all";
            break;
        default:
            aiLog << "xz";
            break;
        }
        aiLog << endl;
    }
    // are not we in god mode?
    CPlayer *pPlayer = GetUnit()->GetOwner();
    if (pPlayer)
    {
        if (pPlayer->bGod >= 2)
            return completeAttack(FALSE);
        if (ModConditionalCombat::RejectOtherExperienceOwner(inheritedDefense,
                pExpDest && pExpDest->GetOwner() && pPlayer != pExpDest->GetOwner()))
            return completeAttack(FALSE);
    }
    //
    SAttackParams apDefender;
    ModConditionalCombat::QueryDefense(inheritedDefense,
        [&](){ModRuntime::Current()->ConditionalAttackParams(rpgUnitStats,*lpUnit,apDefender,true);},
        [&](){GetAttackParams(apDefender);});
    //
    if (lpAttackPortion->fBackStabMultiplier > 1)
        apDefender.nDefense = 0;
    NewCombat::Strike* strike = ModRuntime::Current() ? ModRuntime::Current()->StrikeOf(*lpAttackPortion) : nullptr;
    if (!strike && ModConditionalCombat::CustomEquipmentPolicy(inheritedDefense))
    if (CModPackage *mod = ModRuntime::Current())
        if (!mod->CombatSetting("JMVBackstabDefenderEquipment"))
        {
            const CItemWeapon *weapon = lpUnit->GetCurrentQWeapon();
            if (weapon)
            {
                const ERPGWeaponTypes type = weapon->GetWeaponType();
                if ((type >= RPGWST_HANDS1 && type <= RPGWST_HANDS7) ||
                    type == RPGWST_BOW || type == RPGWST_CROSSBOW)
                    lpAttackPortion->fBackStabMultiplier = 1.0f;
            }
        }
    if (auto* historyOwner=strike ? nullptr : ModRuntime::Current())
        historyOwner->CompensateHitHistory(rpgUnitStats,*lpUnit,pAttacker,*lpAttackPortion,apDefender.nDefense,explicitCustom);
    std::function<void()> castEnchantment;
    if (lpAttackPortion->fpToHit >= apDefender.nDefense)
    {
        reflection.accepted=true; // accepted hit, before armour and HP delta
        // Парирование, щит и броня это тоже касание, чары сработают. Скользящий удар их не будит. После удара: сперва он, потом они.
        std::shared_ptr<CItemWeapon> enchanted;
        bool enchantedLeft = false;
        if (auto* owner = ModRuntime::Current(); strike && strike->glance >= 1 && owner && owner->TakeWeaponSpell(*lpAttackPortion))
        {
            enchanted = owner->AttackWeapon(*lpAttackPortion);
            enchantedLeft = owner->AttackIsLeft(*lpAttackPortion);
        }
        castEnchantment = [=]() {
            auto* source = enchanted && pAttacker && !pAttacker->IsDead() ? dynamic_cast<CUnitServer*>(pAttacker->GetUnitSpecific()) : nullptr;
            if (source) source->UseCurrentWeaponSpell(lpUnit, enchanted.get(), enchantedLeft, IsFlyingBlow(enchanted.get()));
        };
        rpgUnitStats.bFlags |= RPGSTAT_SHOWHPFLY;
        AddUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);
        //
        UseArmorSpells(true);
        CItemWeapon *pAttackerWeapon = pAttacker != 0 ? pAttacker->GetCurrentQWeapon() : 0;
        auto* mod=ModRuntime::Current();
        BOOL damageApplied;
        if (strike)
        {
            // Удар забирает свои числа и оружие: запись исчезнет вместе с ним.
            const NewCombat::Strike blow = *strike;
            const auto weapon = mod->AttackWeapon(*lpAttackPortion);
            pAttackerWeapon = weapon.get();
            mod->ForgetAttack(*lpAttackPortion);
            const auto rules = NewCombat::Current();
            NewCombat::Outcome outcome;
            damageApplied = rpgUnitStats.ProcessNewStrike(lpUnit, GetMapObjectServer()->GetRPGStats(), *lpAttackPortion, pAttackerWeapon,
                pAttacker, rules, blow, NewCombat::TargetOf(rules, *this), outcome);
            journalCritical = outcome.crit ? 1 : 0;
            afterStrike = TalentsAfterStrike(blow, outcome, pAttacker, pAttackerWeapon,
                beforeSkillHp - GetMapObjectServer()->GetRPGStats()->ssHP.fpCurrent);
        }
        else if(mod&&mod->CombatSetting("JMVAttacks")){auto defense=mod->IncomingAttack(rpgUnitStats,*lpUnit,pAttacker,*lpAttackPortion,ModNativeCrtRandom::Random(100));auto weapon=mod->AttackWeapon(*lpAttackPortion);if(weapon)pAttackerWeapon=weapon.get();defense.critical=mod->ConsumeCritical(*lpAttackPortion);journalCritical=defense.critical?1:0;observed.Defense(defense.block,defense.parryChance,defense.damageMultiplier,defense.parry,journalCritical);damageApplied=rpgUnitStats.ProcessModAttackPortion(lpUnit,GetMapObjectServer()->GetRPGStats(),lpAttackPortion,pAttackerWeapon,pAttacker,defense);}
        else if(mod&&ModCustomLower::Custom0(false,explicitCustom)){
            if(pAttacker&&pAttackerWeapon){int leftSlot=mod->CustomLeft(*pAttacker);auto*left=leftSlot>=0?pAttacker->GetQWeapon(leftSlot):nullptr;
                bool valid=left&&!left->IsBroken()&&left->GetWeaponType()!=RPGWST_HANDS1;
                if(ModCustomLower::SelectLeft(true,valid,[](){return int(random.Get(0,1));},[&](){return left->GetHP()/left->GetMaxHP()>pAttackerWeapon->GetHP()/pAttackerWeapon->GetMaxHP();}))pAttackerWeapon=left;
            }
            auto defense=mod->IncomingCustomAttack0(rpgUnitStats,*lpUnit,pExpDest,*lpAttackPortion);
            journalCritical=defense.critical?1:0;
            observed.Defense(defense.block,defense.parryChance,defense.damageMultiplier,defense.parry,journalCritical);
            damageApplied=rpgUnitStats.ProcessModAttackPortion(lpUnit,GetMapObjectServer()->GetRPGStats(),lpAttackPortion,pAttackerWeapon,pExpDest,defense);
        }
        else damageApplied=rpgUnitStats.ProcessAttackPortion(lpUnit,GetMapObjectServer()->GetRPGStats(),lpAttackPortion,pAttackerWeapon);
        if (damageApplied && lpAttackPortion->fpDamagePercentage >= 1 && IsReading())
            ++talents.endured; // «Железная воля», тики огня и тумана не в счёт
        if (damageApplied)
        {
            if (pAttacker && !lpAttackPortion->IsMagicAttack())
            {
                if (pAttacker->GetTypeID() != MOTID_HUMAN)
                    lpUnit->rpgUserUnitStats.wAttackerPrototype = static_cast<WORD>(pAttacker->GetSubtypeID() +
                                                                  RPGWST_MAGIC);
                else
                    lpUnit->rpgUserUnitStats.wAttackerPrototype = static_cast<CUnitServer *>(
                                                                      pAttacker->GetUnitSpecific())
                                                                      ->GetCurrentWeaponType();
            }
            else
                lpUnit->rpgUserUnitStats.wAttackerPrototype = RPGWST_UNKNOWN;
            rpgUnitStats.RecalcStats(GetMapObjectServer()->GetRPGStats(), lpUnit);
            AddUpdateMask(CMapObject::VLD_MASK_STATS);
            AddUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);
            GameJournal::ObserveDamage(pAttacker, lpUnit, beforeSkillHp-GetMapObjectServer()->GetCurrentHP(), 1, journalCritical);
            if (!bWasCorpse)
            {
                TakeDamage(pAttacker, lpAttackPortion->bAreaEffect);
                if(skillImpact==ModSkills::ImpactCripple&&!lpUnit->IsDead()&&mod)mod->ApplyCripple(*lpUnit);
                if(skillImpact==ModSkills::ImpactPowerHit&&pAttacker)PowerHitFeedback(pAttacker,beforeSkillHp);
                if(pAttacker&&beforeSkillHp>GetMapObjectServer()->GetRPGStats()->ssHP.fpCurrent&&
                   (skillImpact==ModSkills::ImpactCripple||skillImpact==ModSkills::ImpactPreciseHit)){
                    const char* resource=skillImpact==ModSkills::ImpactCripple?"skills\\cripplinghit\\1.wav":"skills\\precisehit\\1.wav";
                    if(auto*sound=theWorld.GetSoundManager())sound->BeginFX(resource,8000,lpUnit->GetCP(),5,25,FALSE);
                }
                // if unit was killed pExpDest will get exp for that
                // killing units with owner does not give you exp
                if (!bWasCorpse && GetUnit()->IsDead() && pExpDest && pExpDest->GetOwner() &&
                    !bHadOwner)
                {
                    RewardKill(pExpDest);
                }
            }
            observed.Finish(true, true);
            castEnchantment();
            return completeAttack(TRUE);
        }
    }
    // modify friend or foe information
    if (pAttacker)
    {
        if (pAttacker->WhoAmI() == HPC_UNIT)
            ((CWorldServer *)GetWorld())
                ->fof.MakeDamage(pAttacker, lpUnit, 10); // 10 - amount of damage
    }
    //
    GameJournal::ObserveDamage(pAttacker, lpUnit, 0, lpAttackPortion->fpToHit < apDefender.nDefense ? 0 : 2, journalCritical);
    logic.TakeDamage(pAttacker);
    observed.Finish(lpAttackPortion->fpToHit >= apDefender.nDefense, false);
    if (castEnchantment)
        castEnchantment();

    return completeAttack(FALSE);
}
/////////////////////////////////////////////////////////////////////////////////////
// Опыт за убитого и «Кровавый раж» убившему.
void CUnitServer::RewardKill(CUnit *killer)
{
    if (!killer || !killer->GetOwner())
        return;
    const auto *mod = ModRuntime::Current();
    const float experience = GetUnit()->GetPrototype()->fExp;
    ((CWorldServer *)GetWorld())->GainExperience(killer->GetOwner(),
        mod ? static_cast<float>(ModSpells::KillExperience(experience, mod->CombatSetting("JMVExpMult"))) : experience);
    auto *server = killer->IsDead() ? nullptr : dynamic_cast<CUnitServer *>(killer->GetUnitSpecific());
    if (server && Talents::Has(server->rpgUnitStats, Talents::Rage))
        server->EnterRage();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::EnterRage()
{
    const auto rules = NewCombat::Current();
    const int now = theWorldServer.GetSegmentTimeCounter();
    // Пауза после смертельного удара уже идёт, раж короче делает и её. Второй раз подряд не укорачиваем.
    if (!Talents::State::Ready(talents.rage, now) && nCanAttackTime > now)
        nCanAttackTime = now + int((nCanAttackTime - now) / Talents::Faster(rules.rageSpeed));
    talents.rage = Talents::State::After(now, rules.rageSeconds);
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::Stun(float seconds)
{
    if (seconds <= 0 || !ModInvincible::UnitValid(lpUnit, true) || lpUnit->IsDead() ||
        (ModInvincible::Mask(lpUnit) & ModInvincible::Bad) || lpUnit->CheckFlag(UNIT_STUN))
        return false;
    CSpellEffect effect;
    effect.nSpellID = SPELL_ID_STUN;
    effect.nDuration = int(seconds * Talents::kTicks + .5f);
    effect.fpPower = 1;
    effect.bQuiet = true;
    lpUnit->AddSpellEffect(effect);
    lpUnit->UpdateFrame();
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// «Жатва»: ближайший к задетому враг, до которого тоже достаёт оружие. damage: сколько прошло по первому.
void CUnitServer::ReapNeighbour(CUnit *struck, float damage)
{
    CUnit *nearest = nullptr;
    float nearestDistance = FLT_MAX;
    CMapObjPtrHashIterator iter;
    for (CMapObject *object = iter.GetFirst(&theWorldServer.dynamicObjs); object; object = iter.GetNext())
    {
        if (object->WhoAmI() != HPC_UNIT || object == struck || object == lpUnit)
            continue;
        CUnit *unit = static_cast<CUnit *>(object);
        if (!ModInvincible::UnitValid(unit, true) || unit->IsDead() || !lpUnit->IsEnemy(unit))
            continue;
        const float reach = EncounterAttackRange(unit) + .5f;
        const float distance = distanceXY2(struck->GetCP(), unit->GetCP());
        if (distance < nearestDistance && distanceXY2(lpUnit->GetCP(), unit->GetCP()) <= sqr(reach) &&
            fabs(unit->GetCP().z - lpUnit->GetCP().z) < 2)
        {
            nearest = unit;
            nearestDistance = distance;
        }
    }
    if (auto *server = nearest ? dynamic_cast<CUnitServer *>(nearest->GetUnitSpecific()) : nullptr)
        server->ApplyDirectDamage(damage * NewCombat::Current().reapShare * .01f, lpUnit);
}
/////////////////////////////////////////////////////////////////////////////////////
// «Амбидекстр»: парировали удар, вторая рука сразу отвечает. Своей анимации у ответа нет.
void CUnitServer::ReplyWithLeft(CUnit *target)
{
    auto *mod = ModRuntime::Current();
    if (!mod || lpUnit->IsDead() || target->IsDead() || !lpUnit->IsEnemy(target) || lpUnit->CheckFlag(UNIT_STUN) ||
        distanceXY2(lpUnit->GetCP(), target->GetCP()) > sqr(EncounterAttackRange(target) + .5f))
        return;
    const int part = NewCombat::RandomPart(int(random.Get(0, 19)));
    const int riposte = talents.riposte; // «Зуб за зуб» ждёт обычного удара
    talents.riposte = INT_MIN;
    SRPGAttackPortion portion;
    CreateCurrentWeaponAttackPortion(portion, FALSE, static_cast<ERPGHitLocations>(part), false, true);
    talents.riposte = riposte;
    if (NewCombat::Strike *strike = mod->StrikeOf(portion))
    {
        strike->power = NewCombat::Current().replyDamage * .01f;
        strike->reply = true;
        target->ProcessAttackPortion(&portion, lpUnit, lpUnit);
    }
    mod->ForgetAttack(portion);
}
/////////////////////////////////////////////////////////////////////////////////////
// Что умения делают после удара по этому юниту. Возвращает то, что должно случиться уже после самого удара.
std::function<void()> CUnitServer::TalentsAfterStrike(const NewCombat::Strike &blow, const NewCombat::Outcome &outcome,
                                                      CUnit *attacker, CItemWeapon *weapon, float lost)
{
    using namespace Talents;
    const int now = theWorldServer.GetSegmentTimeCounter(), ready = State::After(now, kReadySeconds);
    if ((outcome.parried || outcome.blocked) && Has(rpgUnitStats, Riposte))
        talents.riposte = ready;
    if (outcome.parried && Has(rpgUnitStats, Moment))
        talents.moment = ready;

    auto *striker = attacker && attacker != lpUnit && !attacker->IsDead()
        ? dynamic_cast<CUnitServer *>(attacker->GetUnitSpecific()) : nullptr;
    if (!striker)
        return {};
    const auto rules = NewCombat::Current();
    if (blow.backstab && !NewCombat::Shoots(weapon) && Has(striker->rpgUnitStats, BladeMagic))
        striker->talents.ambush = ready;
    // Щит и парирование до головы не пускают, шлем не спасает.
    const bool bell = outcome.part == NewCombat::Head && NewCombat::MainType(blow) == NewCombat::Crushing && !outcome.parried &&
        !outcome.blocked && Has(striker->rpgUnitStats, Bell) && !State::Ready(talents.bell, now);
    if (bell)
        talents.bell = State::After(now, rules.bellPause);
    const bool reap = lost > 0 && NewCombat::TwoHandedMelee(weapon) && Has(striker->rpgUnitStats, Reap);
    const int leftSlot = ModStats::LeftHand(*lpUnit);
    CItemWeapon *left = leftSlot >= 0 ? lpUnit->GetQWeapon(leftSlot) : nullptr;
    const bool reply = outcome.parried && !blow.reply && Has(rpgUnitStats, Ambidexter) && lpUnit->GetCurrentQWeapon() && left &&
        left->GetWeaponType() != RPGWST_HANDS1 && !NewCombat::Shoots(left);
    if (!bell && !reap && !reply)
        return {};
    const CMapObjectPtr struck = lpUnit, author = attacker;
    return [=]() {
        if (struck.IsEmpty() || author.IsEmpty())
            return;
        CUnit *victim = (CUnit *)(CMapObject *)struck, *hero = (CUnit *)(CMapObject *)author;
        auto *victimServer = dynamic_cast<CUnitServer *>(victim->GetUnitSpecific());
        auto *heroServer = dynamic_cast<CUnitServer *>(hero->GetUnitSpecific());
        if (!victimServer || !heroServer)
            return;
        if (bell && victimServer->Stun(rules.bellSeconds))
            CombatFeed::ReportEffect(victim, hero, CombatReport::HarmNote(u8"колокольный звон, оглушение", rules.bellSeconds), false);
        if (reap) heroServer->ReapNeighbour(victim, lost);
        if (reply) victimServer->ReplyWithLeft(hero);
    };
}
/////////////////////////////////////////////////////////////////////////////////////
BOOL CUnitServer::Heal(float fpPower)
{
    if (fpPower > 0 && (ModInvincible::Mask(lpUnit) & ModInvincible::Buffs)) return FALSE;
    const float journalBeforeHP=GetMapObjectServer()->GetCurrentHP();
    if (rpgUnitStats.Heal(GetMapObjectServer()->GetRPGStats(), fpPower))
    {
        rpgUnitStats.RecalcStats(GetMapObjectServer()->GetRPGStats(), lpUnit);
        AddUpdateMask(CMapObject::VLD_MASK_STATS);
        AddUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);

        GameJournal::ObserveHeal(lpUnit, GetMapObjectServer()->GetCurrentHP()-journalBeforeHP);
        aiLog << "Unit " << lpUnit->GetID() << " was healed" << endl;
        return TRUE;
    }
    return FALSE;
}
