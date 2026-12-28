#include "StdAfx.h"
#include "UnitServer.h"
#include "../Encounters/ModFinalGolem.h"
#include "../Encounters/ModEncounter.h"
#include "../Diagnostics/CorePerf.h"
#include "../LiveObserver/LiveObserver.h"
#include "../Modding/ModPackage.h"
#include "../Scripting/ModScriptMotion.h"
#include "../Rpg/ModOutOfCombatRegeneration.h"
#include "UnitClientSpecific.h"
#include "../Players/PlayerServer.h"
#include "../Math/RandomGen.h"
#include "../World/MapObjectManager.h"
/*==========================================================================================================

        Server specific unit class implementation

        Written by Ivanov Evgeny
        Nival Interactive, 1998

==========================================================================================================*/
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
// радиус, на котором юниты слышат друг друга
const float FP_FOF_HEARRADIUS = 20;
/////////////////////////////////////////////////////////////////////////////////////
// SContSpellInfo
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
// STrainInfo
/////////////////////////////////////////////////////////////////////////////////////
void STrainInfo::RemoveReferencesOn(CMapObject *pTarget)
{
    if (master == pTarget)
    {
        bIsTrain = false;
        master = 0;
    }
}
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
// CUnitServer
/////////////////////////////////////////////////////////////////////////////////////
// ----------------------------- Create/destroy
// ------------------------------------------------------------
CUnitServer::CUnitServer()
{
#ifdef _DEBUG
    pszGameClassName = GetGameClassName();
#endif // _DEBUG
    Clear();
}
CUnitServer::~CUnitServer()
{
    Clear();
}
/////////////////////////////////////////////////////////////////////////////////////
BOOL CUnitServer::Create()
{
    Clear();
    logic.Set(this);
    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::Destroy()
{
    Clear();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::Clear()
{
    scriptWindActive=false;
    ModOutOfCombatRegeneration::Forget(this);
    modLeverTarget=nullptr;modLeverId=0;modLeverRing=false;
    if(auto*mod=ModRuntime::Current())mod->ForgetAttack(level1AP);
    curCommand.Clear();
    nextCommand.Clear();
    reading = {};
    // level0 clear
    bL0Frozen = false;
    bL0MovementFrozen = false;
    level0Animation.Clear();
    // level1 clear
    path.Clear();
    level1Command.Clear();
    level1AP.Clear();
    sufferAnimationMem.Clear();
    eL1State = UL1_NONE;
    nL1SufferDirection = -1;
    bL1PlayingSuffer = false;
    bL1MovementFailed = false;
    bL1SpeedChanged = false;
    bL1MoveAnimationSet = false;
    nL1RunFailCounter = 0;
    currentPose.Clear();
    wishPose.Clear();
    pCastParticle = 0;
    nAttackParamsSetTime = -1;
    // command level clear
    curCommand.cmd = UC_IDLE;
    nextCommand.cmd = UC_NONE;
    nCanAttackTime = 0;
    nMoveToTargetTime = 0;
    bLcCommandFail = false;
    bLcCompletelyDead = false;
    train.Clear();
    bLcChangingPoseToAttack = false;
    // general data clear
    logic.Clear();
    acknowledgements.Clear();
    lastFootstep = NULL;
    fpModSound = 1;
    fpModVision = 1;
    fpSModVision = 1;
    fpSModSound = 1;
    // A new/recycled server may be recalculated before prototype stats are assigned.
    rpgUnitStats = SRPGUnitStats{};
    rpgUnitStats.Clear();
    dwSpellAddonLostSight = 0;
    tameLevel = UTL_NONE;
    nOriginalPlayerNum = -1;
    nPlayerWhoTamed = -1;
    nFootstepGenInterval = 15;
    dwFutureEnemies = 0;
    fpZSpeed = 0;
    animMoveCache.Clear();
    animIdleCache.Clear();
    nBoredCounter = 0;
    activeContSpells.RemoveAll();
    animCallback = 0;
    nCommandExecStart = 0;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! Lowest level interface funtions
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::LowSetDead(BOOL bDead)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    if (lpUnit->bDead == bDead)
        return;
    pWS->aiMap.RemoveObject(lpUnit);
    lpUnit->bDead = bDead;
    if(bDead)ModFinalGolem::Died(*lpUnit);
    BOOL bRv = pWS->aiMap.AddObject(lpUnit);
    ASSERT(bRv);
    if (bDead)
    {
        if (!pCastParticle.IsEmpty())
        {
            pWS->RemoveEffect(pCastParticle->GetID());
            pCastParticle = 0;
        }
    }
    AddUpdateMask(CMapObject::VLD_MASK_FFLAGS);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::LowSetMoving(BOOL bMoving)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    if (lpUnit->bMoving == bMoving)
        return;
    pWS->aiMap.RemoveObject(lpUnit);
    lpUnit->bMoving = bMoving;
    BOOL bRv = pWS->aiMap.AddObject(lpUnit);
    ASSERT(bRv);
    AddUpdateMask(CMapObject::VLD_MASK_FFLAGS);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::LowNewPose(EUnitPose pose)
{
    if (pose == lpUnit->currentPose)
        return;
    lpUnit->currentPose = pose;
    AddUpdateMask(CMapObject::VLD_MASK_POSE);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::LowNewWishPose(EUnitPose pose)
{
    if (pose == lpUnit->wishPose)
        return;
    lpUnit->wishPose = pose;
    AddUpdateMask(CMapObject::VLD_MASK_POSE);
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::GetPathDestination(CPlot3D &ptRes)
{
    if (curCommand.IsMove())
    {
        ptRes = curCommand.ptTarget;
        return true;
    }
    if (nextCommand.IsMove())
    {
        ptRes = nextCommand.ptTarget;
        return true;
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::IsDanger()
{
    if (curCommand.IsCast())
    {
        CSpell *pSpell = GetSpell(curCommand);
        if (pSpell)
        {
            switch (pSpell->GetSubtypeID() >> 16)
            {
            case SPELL_ID_FIREARROW:
            case SPELL_ID_LIGHTNING:
            case SPELL_ID_ACIDRAY:
            case SPELL_ID_FIREBALL:
            case SPELL_ID_INVOKE_LGHTNG:
            case SPELL_ID_COLUMN_ACID:
            case SPELL_ID_FIREWALL:
            case SPELL_ID_WALL_LGHTNG:
            case SPELL_ID_POISONFOG:
            case SPELL_ID_ANTIMAGIC:
                return true;
                /*
                case SPELL_ID_PROT_FIRE:
                case SPELL_ID_PROT_ELECTRIC:
                case SPELL_ID_PROT_ACID:
                case SPELL_ID_EAGLE_SIGHT:
                case SPELL_ID_INFRAVISION:
                case SPELL_ID_DETECT_LIFE:
                case SPELL_ID_INVISIBILITY:
                case SPELL_ID_SILENCE:
                case SPELL_ID_LICHDOM:
                case SPELL_ID_FIREWORKS:
                case SPELL_ID_STENCH:
                case SPELL_ID_CLAIRVOYENCE:
                case SPELL_ID_POSSESSION:
                case SPELL_ID_SHAPECHANGE:
                case SPELL_ID_VISIONFOG:
                case SPELL_ID_HEALING:
                case SPELL_ID_LINK:
                case SPELL_ID_TELEPORT:
                case SPELL_ID_STRENGTHEN:
                case SPELL_ID_WEAKEN:
                case SPELL_ID_REGENERATION:
                case SPELL_ID_FEEBLEMIND:
                case SPELL_ID_SPEED:
                case SPELL_ID_SLOW:
                case SPELL_ID_COMPREHEND:
                case SPELL_ID_STUN:
                case SPELL_ID_CHARM:
                case SPELL_ID_ENLARGE:
                case SPELL_ID_SHRINK:
                case SPELL_ID_CAMPFIRE:*/
            }
        }
    }
    return curCommand.IsAttack();
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! TAME
/////////////////////////////////////////////////////////////////////////////////////
BOOL CUnitServer::Tame(CUnit *pWho, float fpWhoSkill)
{
    CPlayer *pPlayer;
    float fpOurSkill;

    fpOurSkill = rpgUnitStats.GetManualSkillLevel(RPGMSKL_TAME, GetUnit());
    fpOurSkill += GetCurrentTameLevel() * 10;
    if (GetUnit()->GetOwner())
        return TameFailed(pWho);
    // any tries to tame already maximally tamed monster should succeed
    if (GetUnit()->GetOwner() == pWho->GetOwner() && pWho->GetOwner() != 0)
        return TRUE;
    if (fpOurSkill >= fpWhoSkill)
        return TameFailed(pWho);
    switch (tameLevel)
    {
    case UTL_NONE:
        lpUnit->SetPossibleEnemiesMask(~(1 << pWho->GetPlayerNum()));
        tameLevel = UTL_NOTENEMY;
        break;
    case UTL_NOTENEMY:
        nOriginalPlayerNum = lpUnit->GetPlayerNum();
        lpUnit->SetPlayerNum(pWho->GetPlayerNum());
        tameLevel = UTL_ALLY;
        break;
    case UTL_ALLY:
        pPlayer = pWho->GetOwner();
        if (pPlayer)
        {
            pPlayer->RemoveTamedFromControl();
            lpUnit->SetPlayerNum(pWho->GetPlayerNum());
            lpUnit->SetOwner(pPlayer);
            logic.AddMotivation(dbgnew CUMTamed);
            logic.environment.seenCorpses.RemoveAll();
            logic.environment.freshCorpses.RemoveAll();
            tameLevel = UTL_CONTROL;
        }
        break;
    }
    nPlayerWhoTamed = pWho->GetPlayerNum();
    logic.StartIdle();
    CmdWait();
    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
// попытка приручить провалилась
BOOL CUnitServer::TameFailed(CUnit *pWho)
{
    // if tame on next level failed remove all tame
    if (GetPlayerWhoTamed() == pWho->GetPlayerNum())
        RemoveTame();
    ((CWorldServer *)GetWorld())->fof.MakeDamage(pWho, GetUnit(), 10);
    return FALSE;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::RemoveTame()
{
    if (tameLevel == UTL_NONE)
        return;
    logic.RemoveMotivation(AI_UM_TAMED);
    lpUnit->SetOwner(0);
    lpUnit->SetPossibleEnemiesMask(0xFFFFFFFF);
    if (tameLevel > UTL_NOTENEMY)
        lpUnit->SetPlayerNum(nOriginalPlayerNum);
    tameLevel = UTL_NONE;
}
/////////////////////////////////////////////////////////////////////////////////////
int CUnitServer::GetPlayerWhoTamed()
{
    if (tameLevel == UTL_NONE)
        return -1;
    return nPlayerWhoTamed;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! Supporting code
/////////////////////////////////////////////////////////////////////////////////////
// main function, processing units low level commands and actions
int CUnitServer::Segment()
{
    if(ModEncounter::Arena(theWorldServer))FinishEncounterPerformance();
    CorePerf::Scope coreTiming(CorePerf::UnitSegment);
    // Observe loaded status without serializing cached speed.
    if(auto*mod=ModRuntime::Current()){float factor=mod->CrippledSpeed(*lpUnit);if(factor!=lastCrippledFactor){lastCrippledFactor=factor;L1SpeedChanged();}}
    if (!lpUnit->bDead)
    {
       // mana and health regeneration
            if (((CMapObjectServer *)lpUnit->GetMapObjectSpecific())
                    ->GetRPGStats()
                    ->Regenerate(rpgUnitStats, lpUnit, curCommand.cmd != UC_IDLE))
            {
                rpgUnitStats.RecalcStats(GetMapObjectServer()->GetRPGStats(), lpUnit);
                AddUpdateMask(CMapObject::VLD_MASK_STATS);
                AddUpdateMask(CMapObject::VLD_MASK_UNIT_STATS);
            }
       //
        if (!lpUnit->RiddenMount()) CreateFootstep();
        UseContinousSpells();
        // CRAP перерасчет заметности объекта
        if (lpUnit->IsHero()) //>CheckFlag( UNIT_RECALC_DETECT ) )
        {
            logic.environment.CalcNotability(this, lpUnit->sensesDetection);
            AddUpdateMask(CMapObject::VLD_MASK_DETECTIONS);
            // bored processing
            nBoredCounter++;
            if (nBoredCounter > 500 && random.Get(0, 1000) == 0)
            {
                if (lpUnit->GetOwner() &&
                    ((CPlayerServer *)lpUnit->GetOwner()->GetPlayerSpecific())->dangerState ==
                        WDS_NORMAL)
                {
                    InformFailure(ACK_HERO_BORED);
                    nBoredCounter = 400;
                }
                else
                    nBoredCounter = 0;
            }
        }
        // process acknowledgements
        acknowledgements.Segment(this);
        // process logic
        { CorePerf::Scope coreTiming(CorePerf::UnitAI); CorePerf::InsideAi insideAi; logic.Segment(); }
        lpUnit->ResetFlag(MAPOBJ_MOVED);
        RecalcEnemy();
        // commands execution
        if (L1IsAttacking() || meleeRecoveryTarget!=-1) CheckChaseRecovery();
        if (L1IsInterruptable())
            LcSegment();
        else
        {
            if (L1IsAttacking() && nextCommand.IsMove())
                L1CancelAttack(true);
        }
        L1Segment();
        CombatFeed::WatchOutfit(lpUnit);
    }
    else
    {
        CWorldServer *pWS = (CWorldServer *)GetWorld();
        if (lpUnit->cp.z > 0)
        {
            fpZSpeed += 0.01f;
            lpUnit->cp.z -= fpZSpeed;
            lpUnit->cp.z = Max(0.0f, lpUnit->cp.z);
            AddUpdateMask(CMapObject::VLD_MASK_POSROT);
        }
        if (!bLcCompletelyDead && level0Animation.animations.GetSize() == 0)
        {
            bLcCompletelyDead = true;
            // find suitable rot for corpse to be lootable
            // inform everybody about this event
            pWS->InformAboutUnitDeath(lpUnit);
            // remove from owner, and maybe this is gameover
            CPlayer *pPlayer = lpUnit->GetOwner();
            lpUnit->SetOwner(0);
            if (pPlayer && pPlayer->IsMainHero(lpUnit))
                pPlayer->GetPlayerSpecific()->GameOver();
            else
            {
                logic.ClearRefs();
                acknowledgements.Clear();
            }
            curCommand.Clear();
            nextCommand.Clear();
        }
    }
    L0Segment();
    return 1;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::RemoveReferencesOn(CMapObject *pTarget)
{
    if (pTarget == 0)
        return;
    if (curCommand.pTarget == pTarget)
        LcCancelCommand();
    if (nextCommand.pTarget == pTarget)
        CmdWait();
    if (level1Command.nTargetID == pTarget->GetID())
        L1CancelAttack();
    logic.RemoveReferencesOn(pTarget);
    train.RemoveReferencesOn(pTarget);
}
/////////////////////////////////////////////////////////////////////////////////////
// послать сообщение пользователю, что какое-либо действие окончилось неудачей
void CUnitServer::InformFailure(DWORD dwAction, bool lowPassage)
{
    LiveObserver::PlayerOrderRefusal(lpUnit->GetID(), dwAction);
    if (!IsHeroAck(dwAction) && dwAction != ACK_UNIT_BECOME_KILLER)
        return;
    if (dwAction == ACK_NOTHING)
        return;
    CPlayer *pPlayer = lpUnit->GetOwner();
    if (pPlayer)
        ((CPlayerServer *)pPlayer->GetPlayerSpecific())->SendFailure(lpUnit, lowPassage ? dwAction | ACK_LOW_PASSAGE : dwAction);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::InformAttackPathNotFound(const SUnitCommand &cmd)
{
    InformPathNotFound(cmd.cmd == UC_ATTACK ? ACK_HERO_REFUSE_NO_WAY_TO_ATTACK : ACK_HERO_REFUSE_PATH_NOT_FOUND,
                       cmd.GetTargetCP(), GetHitDist(cmd));
}
/////////////////////////////////////////////////////////////////////////////////////
// отказ из-за пути: игроку заодно говорим, помешал ли рост
void CUnitServer::InformPathNotFound(DWORD dwAction, const CPlot3D &ptGoal, float fpReach)
{
    auto &map = ((CWorldServer *)GetWorld())->aiMap;
    // стрелку мешает не рост, а обзор
    const bool close = fpReach < 3;
    InformFailure(dwAction, close && lpUnit->GetOwner() && map.Navigation().LowPassage(
                                lpUnit, {ptGoal.x, ptGoal.y, map.GetTileHeight(ptGoal)}, Max(0.3f, fpReach)));
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! FOOTSTEPs
/////////////////////////////////////////////////////////////////////////////////////
// расстояние между соседними следами не должно превосходить 1.5 метра, из этих
// соображений выбирается nFootstepGenInterval
void CUnitServer::CreateFootstep()
{
    if ((theWorldServer.GetSegmentTimeCounter() & nFootstepGenInterval) == 0)
    {
        if (lastFootstep)
        {
            lastFootstep->ptPointPosition.x = lpUnit->GetCP().x;
            lastFootstep->ptPointPosition.y = lpUnit->GetCP().y;
        }
        lastFootstep = theWorldServer.aiMap.marks.AddFootStep(lpUnit->GetCP(), this);
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// числа указанные здесь зависят от расстояния на котором распознаются следы ( здесь
// считается, что это расстояние равно 3-м ai тайлам) и количества сегментов в секунду
// считается, что 15
void CUnitServer::CalcNewFootstepGenInterval()
{
    if (L1IsMoving())
    {
        float fpSpeed = lpUnit->GetSpeed();
        if (fpSpeed > 1.2f) // 1.5f ) is exact value
            nFootstepGenInterval = 0;
        else if (fpSpeed > 0.6f) // 75f )
            nFootstepGenInterval = 1;
        else if (fpSpeed > 0.3f) // 375f )
            nFootstepGenInterval = 3;
        else if (fpSpeed > 0.15f) // 19f )
            nFootstepGenInterval = 7;
        else
            nFootstepGenInterval = 15;
    }
    else
        nFootstepGenInterval = 15;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! DIPLOMACY spreading
/////////////////////////////////////////////////////////////////////////////////////
union UFloatInt
{
    float fp;
    int n;
};
static UFloatInt maxRange = { 0 }; // FP_FOF_HEARRADIUS * FP_FOF_HEARRADIUS };

static inline int CanHear(const CUnit *pA, const CUnit *pB)
{
    UFloatInt range;
    float fpx = pA->GetCP().x - pB->GetCP().x, fpy = pA->GetCP().y - pB->GetCP().y;
    range.fp = fpx * fpx + fpy * fpy;
    return range.n < maxRange.n;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::RemovePendingDiplomacy()
{
    dwFutureEnemies = 0;
    logic.environment.RemoveDiplomacyMsgs();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::HearNewEnemiesMsg(DWORD dwNewEnemies)
{
    lpUnit->AddEnemyMask(dwNewEnemies);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::InformAboutEnemy(CUnit *pWho, DWORD dwNewEnemiesMask)
{
    dwFutureEnemies |= dwNewEnemiesMask;
    CString szInfo;
    for (int i = 0; i < 32; i++)
    {
        if (dwNewEnemiesMask & (1 << i))
        {
            CString szCur;
            szCur.Format("Unit %i claims that player %i are enemies! ", pWho->GetID(), i);
            szInfo = szInfo + szCur;
        }
    }
    logic.environment.HearNewEnemies(dwNewEnemiesMask, 30, szInfo);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::RecalcEnemy()
{
    if (!lpUnit->CheckFlag(UNIT_RECALCENEMY))
        return;
    lpUnit->ResetFlag(UNIT_RECALCENEMY);

    dwFutureEnemies |= lpUnit->GetEnemyMask();

    CFofTracker &fof = ((CWorldServer *)lpUnit->GetWorld())->fof;
    CMapObjectPtrList &nearUnits =
        *logic.GetUnitsList(); // using nearUnits from logic, this is reasonable and fast
    POSITION pos;
    int nCurrentPlayer, nOtherPlayer;
    nCurrentPlayer = lpUnit->GetPlayerNum();
    ASSERT("unit has invalid playernum" && nCurrentPlayer >= 0 && nCurrentPlayer < N_MAX_PLAYERS);
    pos = nearUnits.GetHeadPosition();
    maxRange.fp = sqr(logic.GetCallForHelpRadius());
    while (pos)
    {
        CUnit *pOther = (CUnit *)nearUnits.GetNext(pos);
        nOtherPlayer = pOther->GetPlayerNum();
        ASSERT("unit has invalid playernum" && nOtherPlayer >= 0 && nOtherPlayer < N_MAX_PLAYERS);
        if (fof.IsPlayerAlly(nCurrentPlayer, nOtherPlayer))
        {
            if (CanHear(pOther, lpUnit))
            {
                DWORD dwOtherFutureEnemies = ((CUnitServer *)(pOther->GetUnitSpecific()))
                                                 ->dwFutureEnemies;
                if ((lpUnit->GetEnemyMask() ^ dwOtherFutureEnemies) != 0)
                {
                    int nEnemyHasChanged = lpUnit->GetEnemyMask() & ~dwOtherFutureEnemies;
                    int nReverseInfo = pOther->GetEnemyMask() & ~dwFutureEnemies;
                    if (nEnemyHasChanged)
                        ((CUnitServer *)pOther->GetUnitSpecific())
                            ->InformAboutEnemy(lpUnit, nEnemyHasChanged);
                    if (nReverseInfo)
                        InformAboutEnemy(pOther, nReverseInfo);
                }
            }
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! RPG system work
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::TimeOfDayChanged()
{
    // recalc bonuses to vision/ detection
    RecalcAIParams();
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! New commands from user
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::InitializeUnit()
{
    curCommand.Clear();
    CmdWait();
    currentPose.Convert(lpUnit->currentPose);
    wishPose.Convert(lpUnit->wishPose);
    L1ResetState();
    lpUnit->RecalcAIParams();
    // Сюда попадают не только новые юниты, но и те, кого передвинули: крышкой сундука, телепортом, скриптом.
    // Выбранное оружие остаётся в руках, первое берёт только тот, у кого выбора ещё нет.
    if (!lpUnit->GetQWeapon(lpUnit->dwWishWeapon))
        lpUnit->dwWishWeapon = 0;
    L1ChangeWeapon();
    L1StartIdle();
}

bool CUnitServer::EncounterPerformance(int operation)
{
    auto& world=theWorldServer;
    if(!ModEncounter::Arena(world)||!ModInvincible::UnitValid(lpUnit,true)||!ModEncounter::Hero(world,lpUnit))return false;
    if(operation==21){
        auto* peer=theWorld.GetUnit(lpUnit->GetID());
        auto* client=peer?dynamic_cast<CUnitClientSpecific*>(peer->GetUnitSpecific()):nullptr;
        if(client)client->ClearAcks();
        return true;
    }
    if(operation!=22&&operation!=23)return false;
    const auto* entry=static_cast<CMapObjectManager*>(world.GetMapObjectManager())->GetAnimationEntry(lpUnit->GetMaskName(),operation==22?"udeath01":"ucross06");
    if(!entry)return false;
    StopAnimationLoop();CancelScriptWindPending();
    nextCommand.Clear();curCommand.Clear();
    curCommand.cmd=UC_PLAYANIM;curCommand.dwParam=entry->dwEntryIndex;
    SL0AnimationSeq animation;animation.AddSimple(entry->dwEntryIndex,-1);
    L1SetPhase(UL1_SPECIAL_CYCLE);L1StandStill();L0StartAnimation(animation);
    ModEncounter::Set(world,ModEncounter::PerformanceKey(*lpUnit).c_str(),float(operation));
    return true;
}

void CUnitServer::FinishEncounterPerformance(bool leaving)
{
    auto& world=theWorldServer;
    if(!ModEncounter::Hero(world,lpUnit))return;
    const auto key=ModEncounter::PerformanceKey(*lpUnit);
    const float operation=ModEncounter::Read(world,key.c_str());
    if(operation!=22&&operation!=23)return;
    const auto* entry=static_cast<CMapObjectManager*>(world.GetMapObjectManager())->GetAnimationEntry(lpUnit->GetMaskName(),operation==22?"udeath01":"ucross06");
    const bool owned=entry&&eL1State==UL1_SPECIAL_CYCLE&&curCommand.cmd==UC_PLAYANIM&&
        curCommand.dwParam==entry->dwEntryIndex&&level0Animation.animations.GetSize()==1&&
        level0Animation.GetStartId(0)==entry->dwEntryIndex&&level0Animation.GetCycleId(0)==0xffffffffu;
    const bool released=leaving||ModEncounter::Read(world,"EFC.Enabled")!=1||
        (operation==23&&ModEncounter::Read(world,"EFC.Stage")>=7);
    if(!owned||lpUnit->IsDead()||lpUnit->IsInvalid()||released){
        if(owned&&!lpUnit->IsDead()){
            level0Animation.Clear();curCommand.Clear();L1ResetState();
        }
        if(auto* player=world.GetPlayer(0))player->party.vars.DelVar(key.c_str());
    }
}

bool CUnitServer::CurseGesture(bool held)
{
    auto& world=theWorldServer;
    if(!ModEncounter::Curse(world)||!ModInvincible::UnitValid(lpUnit,true))return false;
    const SADEntry* entry=nullptr;const char* selected=nullptr;
    for(const char* name:{"ucast04","ucast01","mcast","cast","uattack"}){
        entry=lpUnit->GetAnimationEntry(name);
        if(entry&&!strncmp(entry->pszAnimationName,name,16)){selected=name;break;}
        entry=nullptr;
    }
    if(!entry)return false;
    if(!held)CmdPlayAnimation(selected);
    else {
        if(const auto* attack=lpUnit->GetAnimationEntry("uattack"))entry=attack;
        StopEncounterMovement();StopAnimationLoop();
        curCommand.cmd=UC_PLAYANIM;curCommand.dwParam=entry->dwEntryIndex;
    }
    SL0AnimationSeq animation;animation.AddSimple(entry->dwEntryIndex,held?-1:GetAnimationLength(entry->dwEntryIndex));
    if(held){L1SetPhase(UL1_SPECIAL_CYCLE);L1StandStill();L0StartAnimation(animation);}
    else L1StartSpecial(animation);
    if(held){
        char key[96];sprintf_s(key,"ZC.Anim%u.Clip",unsigned(lpUnit->GetID()));ModEncounter::Set(world,key,float(entry->dwEntryIndex));
        sprintf_s(key,"ZC.Anim%u.Until",unsigned(lpUnit->GetID()));ModEncounter::Set(world,key,float(world.GetSegmentTimeCounter()+18));
    }
    return true;
}

void CUnitServer::EndCurseGesture()
{
    auto& world=theWorldServer;char key[96];sprintf_s(key,"ZC.Anim%u.Until",unsigned(lpUnit->GetID()));
    if(ModEncounter::Read(world,key)<=0)return;ModEncounter::Set(world,key,0);
    sprintf_s(key,"ZC.Anim%u.Clip",unsigned(lpUnit->GetID()));const DWORD clip=DWORD(ModEncounter::Read(world,key));
    const bool owned=eL1State==UL1_SPECIAL_CYCLE&&curCommand.cmd==UC_PLAYANIM&&curCommand.dwParam==clip&&
        level0Animation.animations.GetSize()==1&&level0Animation.GetStartId(0)==clip;
    if(owned&&!lpUnit->IsDead()&&!lpUnit->IsInvalid()){
        StopEncounterMovement();level0Animation.Clear();L1ResetState();
    }
}

void CUnitServer::StopEncounterMovement()
{
    if(auto* player=logic.GetPlayer())player->DoStop(logic);
    nextCommand.Clear();curCommand.Clear();CancelScriptWindPending();
    L1StopMovement(false);
    path.CreateStand(lpUnit);lpUnit->LowNewRoute();
    lpUnit->SetUpdateMask(CMapObject::VLD_MASK_POSROT);
}
