#include "StdAfx.h"
#include "UnitServer.h"
#include "../LiveObserver/LiveObserver.h"
#include "../Diagnostics/EngineDiagnostics.h"
#include "../Magic/ModTacticalSpells.h"
#include "../Scripting/ModScriptMotion.h"
#include "../Combat/ModPreparedAttack.h"
#include <cmath>
#include "../World/MapObjectManager.h"
// CUnitServer: приём команд Cmd* и их выполнение на уровне Lc.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
// !!! Command level of unit operation
/////////////////////////////////////////////////////////////////////////////////////
// проверить подходит ли цель под команду
bool CUnitServer::LcTargetIsValid(const SUnitCommand &cmd)
{
    bool bCast = cmd.IsCast();
    CMapObject *pTarget = cmd.pTarget;
    if (bCast)
    {
        if (lpUnit->CheckFlag(UNIT_FEEBLED))
            return false;
    }
    if (!pTarget)
    {
        if (bCast)
        {
            CSpell *pSpell = GetSpell(cmd);
            if (pSpell && pSpell->IsOnTile())
                return true;
        }
        return false;
    }
    if (pTarget->IsDead() && !cmd.IsLoot() && !cmd.IsScience())
        return false;
    return true;
}
// проверка возможности в текущий момент проиграть анимацию хита длиной nSufferLeng
bool CUnitServer::LcCanPlaySuffer(int nSufferLeng)
{
    if (curCommand.IsAttack() && eL1State == UL1_IDLE)
    {
        if (GetWorldBase()->GetSegmentTimeCounter() + nSufferLeng > nCanAttackTime)
            return false;
    }
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// R158: observe attack authority and displayed positions without changing the decision.
void CUnitServer::TraceMeleeReach(int phase, CMapObject *target, CItemWeapon *weapon,
                                 float predictedDistance2, float hpBefore, float hpAfter)
{
    if (phase < 0 || phase > 2 || curCommand.cmd != UC_ATTACK || !target ||
        target->WhoAmI() != HPC_UNIT)
        return;
    CUnit *victim = static_cast<CUnit *>(target);
    if (!lpUnit->GetOwner() && !victim->GetOwner())
        return;
    if (!weapon) weapon = lpUnit->GetCurrentQWeapon();
    const int type = weapon ? int(weapon->GetWeaponType()) : -1;
    if (type == RPGWST_BOW || type == RPGWST_CROSSBOW ||
        type == RPGWST_HANDS3 || type == RPGWST_HANDS7)
        return;

    const CPlot3D a = lpUnit->GetCP(), b = victim->GetCP();
    const float distance2 = distanceXY2(a, b), reach = GetHitDist(curCommand);
    CUnit *viewA = theWorld.GetMapObjectManager() ? theWorld.GetUnit(lpUnit->GetID()) : nullptr;
    CUnit *viewB = theWorld.GetMapObjectManager() ? theWorld.GetUnit(victim->GetID()) : nullptr;
    if (viewA && viewA->GetSubtypeID() != lpUnit->GetSubtypeID()) viewA = nullptr;
    if (viewB && viewB->GetSubtypeID() != victim->GetSubtypeID()) viewB = nullptr;
    const CPlot3D va = viewA ? viewA->GetCP() : CPlot3D(0, 0, 0);
    const CPlot3D vb = viewB ? viewB->GetCP() : CPlot3D(0, 0, 0);
    const float gapA = viewA ? sqrtf(distanceXY2(a, va)) : -1;
    const float gapB = viewB ? sqrtf(distanceXY2(b, vb)) : -1;
    // These thresholds select diagnostic samples only; they never gate a hit.
    const bool unusual = distance2 > sqr(reach + 1) || gapA > .75f || gapB > .75f;
    static unsigned normal[3] = {}, unusualCount[3] = {}, serial = 0;
    unsigned &count = unusual ? unusualCount[phase] : normal[phase];
    if (count >= 16) return;
    ++count;
    const unsigned sample = ++serial;
    const char *stages[] = {"plan", "recheck", "damage"};
    EngineDiagnostics::Event("MELEE_REACH R158 sample=%u phase=%s a=%d b=%d tick=%d client=%.3f type=%d range=%.3f reach=%.3f limit2=%.3f dist2=%.3f predicted2=%.3f hp=%.3f/%.3f usepoint=%d hit=%d start=%d unusual=%d",
        sample, stages[phase], lpUnit->GetID(), victim->GetID(),
        GetWorldBase()->GetSegmentTimeCounter(), theWorld.GetPreciseTime(), type,
        weapon ? weapon->GetRange() : rpgUnitStats.fpNAWRange, reach,
        level1Command.fpHitDist2, distance2, predictedDistance2, hpBefore, hpAfter,
        curCommand.HasPointOfUse(), level1Command.nHitTime,
        level1Command.nTimeStrikeMoment, unusual);
    EngineDiagnostics::Event("MELEE_POS R158 sample=%u serverA=%.3f/%.3f/%.3f serverB=%.3f/%.3f/%.3f viewA=%d:%.3f/%.3f/%.3f viewB=%d:%.3f/%.3f/%.3f gap=%.3f/%.3f collision=%.3f/%.3f attack=%.3f/%.3f route=%d/%d",
        sample, a.x, a.y, a.z, b.x, b.y, b.z, viewA != nullptr, va.x, va.y, va.z,
        viewB != nullptr, vb.x, vb.y, vb.z, gapA, gapB, lpUnit->GetCollisionDistance(),
        victim->GetCollisionDistance(), lpUnit->GetAttackDistance(),
        victim->GetAttackDistance(), int(path.curSegment.GetMoveType()),
        int(victim->GetUnitSpecific()->GetRoute()->GetMoveType()));
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::LcRecheckAttack()
{
    if(curCommand.cmd==UC_CASTPOINT&&ModSkills::Slot(curCommand.dwParam)>=0)return CanRequestPointSkill(ModSkills::Slot(curCommand.dwParam),curCommand.ptTarget);
    if (curCommand.cmd == UC_CASTPOINT || curCommand.cmd == UC_CASTUNIT)
    {
        if (lpUnit->CheckFlag(UNIT_FEEBLED))
            return false;
    }
    if (curCommand.cmd == UC_CASTPOINT || curCommand.cmd == UC_TRAP)
        return true;
    if (!curCommand.IsAttack() && curCommand.cmd != UC_SKILL && curCommand.cmd != UC_CASTUNIT)
        return false;
    CMapObject *pTarget = curCommand.pTarget;
    CPlot3D ptTargetPos;
    // может цель уже подохла ?
    if (!LcTargetIsValid(curCommand))
        return false;
    // цель находится в пределах досягаемости?
    ptTargetPos = pTarget->GetFuturePosition(level1Command.nHitTime);
    CPlot3D ptOurPos = lpUnit->GetCP();
    float fpDist2 = sqr(ptTargetPos.x - ptOurPos.x) + sqr(ptTargetPos.y - ptOurPos.y);
    TraceMeleeReach(1, pTarget, nullptr, fpDist2);
    return fpDist2 < level1Command.fpHitDist2;
}
/////////////////////////////////////////////////////////////////////////////////////
// this function is called when attack is to be performed
struct PreparedAttackSnapshot {
    CModPackage* mod;
    SRPGAttackPortion ap;
    PreparedAttackSnapshot(CModPackage* owner, const SRPGAttackPortion& source) : mod(owner), ap(source) {
        if (mod) mod->CopyAttack(source, ap);
    }
    ~PreparedAttackSnapshot() { if (mod) mod->ForgetAttack(ap); }
    PreparedAttackSnapshot(const PreparedAttackSnapshot&) = delete;
    PreparedAttackSnapshot& operator=(const PreparedAttackSnapshot&) = delete;
};

void CUnitServer::LcAttackCallback(ERPGHitLocations eAttackLocation, bool bCalledShot, bool leftHand, AttackCallbackOrigin origin)
{
    int pointSkill=PrepareExplosiveShot();if(pointSkill){CombatFeed::ReadingFinished(lpUnit,reading,pointSkill>0);LcCancelCommand();return;}
    const CMapObjectPtr target = curCommand.pTarget;
    auto* mod = ModRuntime::Current();
    const int activeSkillSlot=ModSkills::Slot(curCommand.dwParam);
    int skill=PrepareWeaponSkill(leftHand);
    if (ModPreparedAttack::RejectPreparation(skill, [&] { LcCancelCommand(); })) return;
    const char* activeSkillCode=nullptr;
    if(skill>0&&activeSkillSlot>=0){auto*activeSpell=GetSpell(activeSkillSlot);if(activeSpell&&activeSpell->GetPrototype())activeSkillCode=activeSpell->GetPrototype()->szCodeName;}
    switch (curCommand.cmd)
    {
    case UC_CASTPOINT:
    case UC_CASTUNIT:
        UseSpell();
        LcCancelCommand();
        break;
    case UC_SKILL:
        UseSkill(target);
        LcCancelCommand();
        break;
    case UC_ATTACK:
        if (origin == AttackCallbackOrigin::Original && skill == 0) break;
        ModPreparedAttack::DeliverProjectiles(skill ? skill : 1,
            [&] { return std::make_unique<PreparedAttackSnapshot>(mod, level1AP); },
            [&](int index, int count, bool weaponSpell) {
                UseAttack(target, level1AP, weaponSpell, index, count, activeSkillCode, origin);
            },
            [&](const std::unique_ptr<PreparedAttackSnapshot>& retained) {
                mod->ScheduleDoubleShot(*lpUnit, target, retained->ap);
            });
        if (!target.IsEmpty() && target->WhoAmI() == HPC_UNIT && eAttackLocation < RPGHL_ALL)
        {
            CUnit *pTarget = (CUnit *)(CMapObject*)target;
            CUnitServer *pUS = (CUnitServer *)pTarget->GetUnitSpecific();
            if (pUS->rpgUnitStats.hls[eAttackLocation].state != RPGALS_ACTIVE)
            {
                if (eAttackLocation == (ERPGHitLocations)curCommand.nQSpellNum)
                    curCommand.nQSpellNum = (int)RPGHL_ALL;
            }
        }
        break;
    case UC_TRAP:
        UseTrap();
        LcCancelCommand();
        break;
    }
    ModPreparedAttack::CancelReady(skill > 0, [&] { LcCancelCommand(); });
}
/////////////////////////////////////////////////////////////////////////////////////
// перезапустить текущую команду
void CUnitServer::LcRestartCommand()
{
    if (nextCommand.cmd == UC_NONE)
        nextCommand = curCommand;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::LcChangePose()
{
    bool bRv;
    if (currentPose.pose == wishPose.pose && currentPose.bAggressive == wishPose.bAggressive)
        return false;
    bool bChangePose = currentPose.pose != wishPose.pose;
    // пытаемся менять текущую позу на новую
    SL1Pose prevPose = currentPose;
    theWorldServer.aiMap.RemoveObject(lpUnit);
    // bTest - был ли исходный тайл проходимым
    bool bTest = theWorldServer.aiMap.CanPutUnit(lpUnit), bCanChange = false;
    // хитрый способ определения возможности смены позы
    if (currentPose.pose == wishPose.pose)
        bCanChange = true;
    currentPose = wishPose;
    lpUnit->currentPose = currentPose.Get();
    lpUnit->RecalcAIParams();
    //
    if (!bCanChange)
    {
        if (bTest)
            bCanChange = theWorldServer.aiMap.CanPutUnit(lpUnit);
        else
            bCanChange = theWorldServer.aiMap.CanPutUnitRelaxed(lpUnit);
    }
    //
    if (bCanChange)
        bRv = theWorldServer.aiMap.AddObject(lpUnit);
    else
        bRv = false;

    AddUpdateMask(CMapObject::VLD_MASK_POSE);
    if (!bRv)
    {
        currentPose = prevPose;
        lpUnit->currentPose = currentPose.Get();
        wishPose.pose = currentPose.pose;
        if (wishPose.pose != UP_STAND)
            wishPose.bRun = 0;
        lpUnit->wishPose = wishPose.Get();
        lpUnit->RecalcAIParams();
        bRv = theWorldServer.aiMap.AddObject(lpUnit);
        InformFailure(ACK_HERO_REFUSE_CANT_CHANGE_POSE);
        ASSERT(bRv);
        return false;
    }
    // if ( lpUnit->GetTypeID() == MOTID_HUMAN )
    // !IsMoveAnimation( level0Animation )
    if (L1IsMoving() && bChangePose)
        L1ResetState();
    if ((!L1IsMoving() || bChangePose) && (curCommand.cmd != UC_ATTACK))
    {
        // here we start transition animation with L1StartSpecial
        SL0AnimationSeq res;
        if (GetTransAnimation(res, prevPose, currentPose))
        {
            L1ResetState();
            L1StartSpecial(res);
        }
    }
    lpUnit->RecalcAIParams();
    if (bChangePose && lpUnit->GetOwner())
        GameJournal::Event("UNIT", "pose_changed", "unit=%d previous=%d current=%d at=(%.3f,%.3f)",
                           lpUnit->GetID(), int(prevPose.Get()), int(currentPose.Get()),
                           lpUnit->GetCPX(), lpUnit->GetCPY());
    LcRestartCommand();
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::LcCanChangePose(EUnitPose p)
{
    SL1Pose pp;
    pp.Convert(p);
    if (pp.pose == currentPose.pose)
        return true;
    //
    EUnitPose prevUPose = lpUnit->currentPose;
    theWorldServer.aiMap.RemoveObject(lpUnit);
    lpUnit->currentPose = p;
    lpUnit->RecalcAIParams();
    //
    bool bCanChange = theWorldServer.aiMap.CanPutUnit(lpUnit);
    lpUnit->currentPose = prevUPose;
    lpUnit->RecalcAIParams();
    bool bRv = theWorldServer.aiMap.AddObject(lpUnit);
    ASSERT(bRv);
    return bCanChange;
}
/////////////////////////////////////////////////////////////////////////////////////
// конвертировать позы - текущую и желаемую из нескольких источников
void CUnitServer::LcConvertPoses()
{
    if (curCommand.IsAttack()) //|| curCommand.cmd == UC_SKILL )
        SetAggression(true);
    else
    {
        // if unit is under player control
        if (lpUnit->GetOwner())
            SetAggression(false);
    }
    currentPose.Convert(lpUnit->currentPose);
    wishPose.Convert(lpUnit->wishPose);
    if (curCommand.bDoItFast && currentPose.pose == UP_STAND)
    {
        const CModPackage *mod = ModRuntime::Current();
        const CMapObjectServer *specific = GetMapObjectServer();
        const float mana = specific ? specific->GetCurrentMP() : 1.0f;
        // The ASI x87 equality also treats unordered (NaN) as zero.
        if (mod && mod->SpellAddon().Feature40() == 1 &&
            specific && (mana == 0.0f || mana != mana))
            curCommand.bDoItFast = false;
        else
            wishPose.bRun |= 2;
    }
    // животные бегают в агрессивном состоянии
    if (!lpUnit->GetOwner() && wishPose.bAggressive)
        wishPose.bRun |= 1;
}
/////////////////////////////////////////////////////////////////////////////////////
// nextCommand заменияет curCommand
void CUnitServer::LcStartNextCommand()
{
    detourRetry = {};
    curCommand = nextCommand;
    nextCommand.Clear();
    if (curCommand.bDoItFast && currentPose.pose != UP_STAND)
    {
        if (!(curCommand.IsAttack() || curCommand.IsCast() || curCommand.IsSkill()) ||
            !CanAttack(curCommand))
            LowNewWishPose(UP_STAND);
    }
    LcConvertPoses();
    nCommandExecStart = theWorldServer.GetSegmentTimeCounter();
}
/////////////////////////////////////////////////////////////////////////////////////
// stop execution of current command
void CUnitServer::LcCancelCommand()
{
    if(auto*mod=ModRuntime::Current())mod->ForgetAttack(level1AP);
    curCommand.Clear();
    if (nextCommand.cmd == UC_NONE)
        CmdWait();
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::LcProcessNewCommand()
{
    if (nextCommand.cmd == UC_NONE)
        return false;
    //
    /*
            NConsole::game << "unit = " << lpUnit->GetID() << " cmd = ";
            switch ( nextCommand.cmd )
            {
                    case UC_IDLE: NConsole::game << "idle" << endl; break;
                    case UC_MOVETO: NConsole::game << "moveto" << endl; break;
                    case UC_ROTATE: NConsole::game << "rotate" << endl; break;
                    case UC_ATTACK: NConsole::game << "attack" << endl; break;
                    case UC_CASTPOINT: NConsole::game << "castp" << endl; break;
                    case UC_CASTUNIT: NConsole::game << "castu" << endl; break;
                    case UC_SKILL: NConsole::game << "skill" << endl; break;
                    case UC_PLAYANIM: NConsole::game << "playanim" << endl; break;
                    case UC_PLAYANIMCYCLE: NConsole::game << "playanimc" << endl; break;
                    case UC_NONE: NConsole::game << "none" << endl; break;
                    case UC_TRAP: NConsole::game << "trap" << endl; break;
                    case UC_REST: NConsole::game << "rest" << endl; break;
                    default: NConsole::game << "crap" << endl; break;
            }*/
    // из состояния rest юнит способен выполнить только команду rest или умереть :)
    if (nextCommand.cmd != UC_REST && currentPose.pose == UP_REST)
    {
        lpUnit->wishPose = wishPose.pose = UP_STAND;
        if (LcChangePose())
            return true;
        ASSERT(0);
        // даже не знаю что делать в этом случае - выход из реста всегда должен происходить успешно
        // иначе юнит попадает в беспомощное положение
        // так как условия проходимости для положения stand и rest идентичны (см
        // CUnit::RecalcAIParams()) сюда программа доходить не должна
    }
    switch (nextCommand.cmd)
    {
    case UC_IDLE:
        LcStartNextCommand();
        L1StartIdle();
        return true;
    case UC_REST:
        if (currentPose.pose != UP_REST)
        {
            wishPose.pose = UP_REST;
            lpUnit->wishPose = UP_REST;
            if (LcChangePose())
                return true;
            InformFailure(ACK_HERO_REFUSE_CANT_START_REST);
            LcCancelCommand();
            return false;
        }
        LcStartNextCommand();
        L1StartIdle();
        return true;
    case UC_MOVETO: {
        CWorldServer *pWS = (CWorldServer *)GetWorld();
        bool bRemoveAllies = false;
        CList<CUnit *, CUnit *> removed;

        bLcCommandFail = false;
        LcStartNextCommand();
        // change pose if requested before pathfinding
        if (LcChangePose())
            return TRUE;
        //
        bool bFound;
        if (fabs2(lpUnit->GetCP() - curCommand.ptTarget) < 0.02)
        {
            LcCancelCommand();
            return LcProcessNewCommand();
        }
        LowRemoveUnitsForPathFind(removed, curCommand.ptTarget, curCommand.nQSpellNum != 0);
        lpUnit->bNeedFastPath = ((CWorldServer *)GetWorld())->aiMap.IsWater(lpUnit->GetCP());
        bFound = L1StartMove(curCommand.ptTarget, curCommand.ptTarget.z);
        //
        for (POSITION pos = removed.GetHeadPosition(); pos;)
            pWS->aiMap.AddObject(removed.GetNext(pos));
        // if there is flag to show found path
        if (curCommand.dwParam)
        {
            curCommand.dwParam = 0;
            if (bFound || distanceXY2(curCommand.ptTarget, lpUnit->GetCP()) >= 0.001f)
                ShowFoundMovePath(path, bFound);
        }
        // check for failure
        if (!bFound)
        {
            bLcCommandFail = true;
            LcCancelCommand();
            LcProcessNewCommand();
            return false;
        }
        return true;
    }
    break;
    case UC_ROTATE:
        LcStartNextCommand();
        L1StartRotate(curCommand.ptTarget, curCommand.fpParam);
        return true;
    case UC_ATTACK:
    case UC_CASTUNIT:
    case UC_SKILL:
    case UC_CASTPOINT:
        bLcCommandFail = false;
        LcStartNextCommand();
        L1ResetMoveFailed();
        StartAttack();
        return true;
    case UC_PLAYANIM: {
        LcStartNextCommand();
        SL0AnimationSeq anim;
        anim.Clear();
        anim.AddSimple(curCommand.dwParam, GetAnimationLength(curCommand.dwParam));
        L1StartSpecial(anim);
    }
        return true;
    case UC_PLAYANIMCYCLE: {
        LcStartNextCommand();
        SL0AnimationSeq anim;
        anim.Clear();
        anim.AddCycle(curCommand.dwParam);
        L1StartSpecialCycle(anim);
    }
        return true;
    case UC_TRAP: {
        LcStartNextCommand();
        int nHit;
        SL0AnimationSeq anim;
        GetAttackAnimation(anim, nHit, UC_SKILL, 0);
        level1Command.CreateAimlessAttack(anim, GetWorldBase()->GetSegmentTimeCounter(), nHit);
        L1StartAttack(true, 0);
    }
        return true;
        break;
    }
    ASSERT(0 && "No such command found");
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::LcSegment()
{
    if (LcProcessNewCommand())
    {
        nBoredCounter = 0;
        return;
    }

    LcConvertPoses();

    if (LcChangePose())
        return;

    switch (curCommand.cmd)
    {
    case UC_PLAYANIMCYCLE:
    case UC_IDLE:
        break;
    case UC_MOVETO:
    case UC_ROTATE:
        if (L1IsFree())
        {
            if (L1IsMoveFailed())
            {
                bLcCommandFail = true;
                // в follow не информировать о траблах
                if (!logic.GetPlayerLeader())
                    InformPathNotFound(ACK_HERO_REFUSE_PATH_NOT_FOUND, curCommand.ptTarget, 0);
            }
            CmdWait();
            LcProcessNewCommand();
        }
        break;
    case UC_ATTACK:
    case UC_CASTUNIT:
    case UC_SKILL:
    case UC_CASTPOINT:
        ExecAttack();
        break;
    case UC_PLAYANIM:
        CmdWait();
        LcProcessNewCommand();
        break;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::CancelFollowOnLostSight(CUnit* target)
{
    if (!target || !lpUnit || curCommand.pTarget != target ||
        !lpUnit->GetOwner() || !target->GetOwner())
        return;
    curCommand.cmd = UC_IDLE;
    curCommand.nQSpellNum = 0;
    curCommand.pTarget.Clear();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::CmdRotate(const CPlot3D &vecDest, float fpAngSpeed)
{
    const auto facing=-lpUnit->GetYAxis();
    if (RuntimeDiagnostics::Enabled()) GameJournal::Event("CMD", "rotate","unit=%d requested=%.6f previous=%.6f speed=%.6f",
                       lpUnit->GetID(),std::atan2(vecDest.y,vecDest.x),std::atan2(facing.y,facing.x),fpAngSpeed);
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_ROTATE;
    nextCommand.ptTarget = vecDest;
    nextCommand.pTarget = NULL;
    nextCommand.fpParam = fpAngSpeed;
    nextCommand.bDoItFast = false;
}

void CUnitServer::CmdMoveTo(const CPlot3D &ptDest, bool bRun, bool bGroupCmd, float fpMaxPathDist,const Navigation::Location* goalSupport)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();

    const int id=lpUnit->GetID();const auto at=lpUnit->GetCP();
    const bool wallGuard=(id==42||id==44||id==45||id==52||id==217||id==218||id==219)&&
        at.x>450&&at.x<510&&at.y>310&&at.y<395&&pWS->GetMapObject(43826);
    const bool sameFloor=goalSupport?curCommand.navGoalValid&&
        goalSupport->surface==curCommand.navGoal.surface&&goalSupport->position.z==curCommand.navGoal.position.z:!curCommand.navGoalValid;
    if(wallGuard&&nextCommand.IsEmpty()&&curCommand.IsMove()&&curCommand.pTarget.IsEmpty()&&
       L1IsMoving()&&!bLcCommandFail&&!bL1MovementFailed&&!bL1SpeedChanged&&!bL0Frozen&&!bL0MovementFrozen&&
       !path.bRouteFailed&&!path.navigationPending&&!path.navigationTurned&&!navigationWait&&!navigationRejects&&
       path.navigationGeneration==pWS->aiMap.Navigation().Generation()&&sameFloor&&
       curCommand.bDoItFast==bRun&&curCommand.nQSpellNum==(bGroupCmd?1:0)&&curCommand.ptTarget.z==fpMaxPathDist&&
       curCommand.ptTarget.x==ptDest.x&&curCommand.ptTarget.y==ptDest.y)return;
    CancelScriptWindPending();
    nextCommand.Clear();
    preparedRetreat.points.clear();
    nextCommand.cmd = UC_MOVETO;
    shownPath.valid = false;
    nextCommand.ptTarget = ptDest;
    if(goalSupport){nextCommand.navGoal=*goalSupport;nextCommand.navGoalValid=true;}
    nextCommand.pTarget = NULL;
    nextCommand.bDoItFast = bRun;
    nextCommand.nQSpellNum = bGroupCmd ? 1 : 0;
    nextCommand.dwParam = 0;
    nextCommand.ptTarget.z = fpMaxPathDist;

    CPlayer *pPlayer = lpUnit->GetOwner();
    if (auto* rider=lpUnit->MountedRider()) pPlayer=rider->GetOwner();
    if (pPlayer && ptDest.z != -1313)
    {
        if (!pWS->IsCombatPause())
            nextCommand.dwParam = 1;
        else
        {
            CmdShowMove(ptDest, bGroupCmd, bRun, fpMaxPathDist);
        }
    }
}

void CUnitServer::CmdShowMove(const CPlot3D &ptDest, bool bGroupCmd, bool bRun, float fpMaxPathDist)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();

    SAIPath pathFake;
    CUnitList removed;
    LowRemoveUnitsForPathFind(removed, ptDest, bGroupCmd);
    // change pose to stand in case of run pathfind
    EUnitPose prevPose = lpUnit->currentPose;
    if (bRun && lpUnit->currentPose != UP_STAND && lpUnit->currentPose != UP_RUN)
    {
        pWS->aiMap.RemoveObject(lpUnit);
        lpUnit->currentPose = UP_STAND;
        lpUnit->RecalcAIParams();
        if (!pWS->aiMap.CanPutUnitRelaxed(lpUnit))
            lpUnit->currentPose = prevPose;
        pWS->aiMap.AddObject(lpUnit);
    }
    //
    bool bFound = LowFindPath(ptDest, pathFake, pWS->aiMap.IsWater(lpUnit->GetCP()), fpMaxPathDist,
                             MoveGoalPolicy(lpUnit),
                             nextCommand.navGoalValid?&nextCommand.navGoal:nullptr);
    //
    if (bRun)
    {
        pWS->aiMap.RemoveObject(lpUnit);
        lpUnit->currentPose = prevPose;
        lpUnit->RecalcAIParams();
        pWS->aiMap.AddObject(lpUnit);
    }
    //
    for (POSITION pos = removed.GetHeadPosition(); pos;)
        pWS->aiMap.AddObject(removed.GetNext(pos));
    ShowFoundMovePath(pathFake, bFound);
}

void CUnitServer::CmdAttack(CMapObject *pTarget, ERPGHitLocations hl, bool bRun, DWORD dwAck)
{
    ASSERT(pTarget != lpUnit);
    if (pTarget == 0 || pTarget == lpUnit)
        return;
    if (pTarget->WhoAmI() == HPC_UNIT && hl < RPGHL_ALL)
    {
        CUnit *pT = (CUnit *)pTarget;
        CUnitServer *pUS = (CUnitServer *)pT->GetUnitSpecific();
        if (pUS->rpgUnitStats.hls[hl].state != RPGALS_ACTIVE)
            hl = RPGHL_ALL;
    }
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_ATTACK;
    nextCommand.pTarget = pTarget;
    nextCommand.nQSpellNum = (int)hl;
    nextCommand.bDoItFast = bRun;

    if (!IsTargetReachable(nextCommand))
    {
        InformFailure(ACK_HERO_REFUSE_TARGET_TOO_HIGH);
        nextCommand.Clear();
        return;
    }
    blockedApproach=-1;
    if (!FindAttackPath(nextCommand, dwAck))
    {
        if (pTarget->WhoAmI()==HPC_UNIT && HasBodyMeleeAttack()) {
            bLcCommandFail=true;
            blockedApproach=pTarget->GetID();
        }
        nextCommand.Clear();
    }
}

void CUnitServer::CmdCast(int nQSpellNum, const CPlot3D &pointToCast, bool bRun)
{
    CPlot3D ptCastTo = pointToCast;
    if (IsPotion(nQSpellNum))
    {
        UsePotion(nQSpellNum, 0, pointToCast);
        return;
    }
    if (!CanCastSpell(GetSpell(nQSpellNum), (nQSpellNum & 0x80000000) == 0))
    {
        InformFailure(ACK_HERO_REFUSE_TOO_COMPLEX_SPELL_TO_CAST);
        return;
    }
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_CASTPOINT;
    nextCommand.pTarget = NULL;
    nextCommand.nQSpellNum = nQSpellNum;
    nextCommand.ptTarget = ptCastTo;
    nextCommand.bDoItFast = bRun;

    DWORD dwPositiveAck = IsCastPossible(nextCommand) ? ACK_HERO_ACK_CAST : ACK_NOTHING;
    if (!FindAttackPath(nextCommand, dwPositiveAck))
        nextCommand.Clear();
}

void CUnitServer::CmdCast(int nQSpellNum, CMapObject *pTarget, bool bRun)
{
    if(!pTarget)return;
    auto*mod=ModRuntime::Current();CUnit*target=pTarget->WhoAmI()==HPC_UNIT?static_cast<CUnit*>(pTarget):nullptr;
    CSpell*tacticalSpell=target&&ModTactical::Enabled(lpUnit)?ModTactical::Spell(lpUnit,nQSpellNum):nullptr;ModSkills::Config active;
    bool track=tacticalSpell&&!mod->SkillConfig(tacticalSpell,active);
    if(track&&!lpUnit->IsHero()&&!lpUnit->GetOwner()){
        if(ModTactical::KeepCommand(this,curCommand)||ModTactical::KeepCommand(this,nextCommand))return;
        if(ModTactical::ObsoleteHeal(this,tacticalSpell,target))return;
    }
    bool had=track&&ModTactical::HasCommand(this,nQSpellNum,target);
    CPlot3D ptCastTo = pTarget->GetTargetCP();
    if (IsPotion(nQSpellNum))
    {
        UsePotion(nQSpellNum, pTarget, pTarget->GetCP());
        return;
    }
    // lets check if this unit can cast the spell
    if (!CanCastSpell(GetSpell(nQSpellNum), (nQSpellNum & 0x80000000) == 0))
    {
        InformFailure(ACK_HERO_REFUSE_TOO_COMPLEX_SPELL_TO_CAST);
        return;
    }
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_CASTUNIT;
    nextCommand.pTarget = pTarget;
    nextCommand.nQSpellNum = nQSpellNum;
    nextCommand.ptTarget = CPlot3D(0, 0, 0);
    nextCommand.bDoItFast = bRun;

    DWORD dwPositiveAck = IsCastPossible(nextCommand) ? ACK_HERO_ACK_CAST : ACK_NOTHING;
    if (!FindAttackPath(nextCommand, dwPositiveAck))
        nextCommand.Clear();
    if(track&&!had&&ModTactical::HasCommand(this,nQSpellNum,target))ModTactical::Record(lpUnit,tacticalSpell,nQSpellNum,target);
}

bool CUnitServer::GroupSearchPathMatches(const CPlot3D &target, float tolerance)
{
    const CPlot3D end = path.GetFinalPoint();
    const float dx = path.ptDestination.x - target.x, dy = path.ptDestination.y - target.y;
    const float ex = end.x - target.x, ey = end.y - target.y;
    return !path.bRouteFailed && dx*dx + dy*dy < 0.0001f &&
        ex*ex + ey*ey <= tolerance*tolerance;
}
void CUnitServer::StopGroupSearchMotion()
{
    if (curCommand.cmd == UC_IDLE &&
        (nextCommand.cmd == UC_MOVETO || nextCommand.cmd == UC_ROTATE))
    {
        nextCommand.Clear();
        nextCommand.cmd = UC_IDLE;
        nextCommand.pTarget = nullptr;
        nextCommand.bDoItFast = false;
    }
    CmdWait();
}

void CUnitServer::CmdWait()
{
    // Stop must also cancel an approach queued while the body is still idle.
    if(scriptWindActive&&nextCommand.windApproach) {
        CancelScriptWindPending();nextCommand.Clear();nextCommand.cmd=UC_IDLE;
    }
    if (curCommand.cmd == UC_IDLE)
        return;
    // CRAP
    if (nextCommand.cmd == UC_PLAYANIM || nextCommand.cmd == UC_PLAYANIMCYCLE)
        return;
    // end of CRAP
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_IDLE;
    nextCommand.pTarget = NULL;
    nextCommand.bDoItFast = false;
}

void CUnitServer::CmdRest()
{
    if (curCommand.cmd == UC_REST)
        return;
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_REST;
    nextCommand.pTarget = NULL;
    nextCommand.bDoItFast = false;
}

void CUnitServer::CmdNewPose(EUnitPose pose)
{
    if (lpUnit->GetOwner())
        GameJournal::Event("CMD", "pose", "unit=%d current=%d requested=%d at=(%.3f,%.3f)",
                           lpUnit->GetID(), int(currentPose.Get()), int(pose),
                           lpUnit->GetCPX(), lpUnit->GetCPY());
    nBoredCounter = 0;
    lpUnit->wishPose = pose;
    if(auto* horse=lpUnit->RiddenMount())
        static_cast<CUnitServer*>(horse->GetUnitSpecific())->NotifyModSpeedChanged();
    if (LcCanChangePose(pose))
    {
        if (pose != UP_RUN || rpgUnitStats.CanRun(true) == ECR_CAN_RUN)
            InformFailure(ACK_HERO_ACK_CHANGE_POSE);
        else
            LiveObserver::PlayerOrderResult(lpUnit->GetID(), PID_CMD_POSE, "cannot_run_in_current_state");
    }
    else
        LiveObserver::PlayerOrderResult(lpUnit->GetID(), PID_CMD_POSE, "cannot_change_pose");
    if (pose != UP_STAND && pose != UP_RUN)
        curCommand.bDoItFast = false;
}

void CUnitServer::CmdNewWeapon(DWORD dwWeapon)
{
    nBoredCounter = 0;
    lpUnit->dwWishWeapon = dwWeapon;
}

void CUnitServer::CmdSkill(CMapObject *pTarget, int nSkill, DWORD dwParam, bool bRun, DWORD dwAck)
{
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_SKILL;
    nextCommand.pTarget = pTarget;
    nextCommand.nQSpellNum = nSkill;
    nextCommand.dwParam = dwParam;
    nextCommand.bDoItFast = bRun;

    if (!FindAttackPath(nextCommand, dwAck))
        nextCommand.Clear();
}

void CUnitServer::CmdSteal(CUnit *pTarget, bool bRun)
{
    // check for availability of stealing
    //	if ( rpgUnitStats.cManualSkills[ RPGMSKL_STEALING ] == 0 )
    //		return;
    if (!pTarget || pTarget->IsDead() || pTarget == lpUnit)
        return;
    CmdSkill(pTarget, RPGMSKL_STEALING, 0, bRun, ACK_HERO_ACK_STEAL_FROM_UNIT);
}

void CUnitServer::CmdTame(CUnit *pTarget, bool bRun)
{
    // check for availability of stealing
    //	if ( rpgUnitStats.cManualSkills[ RPGMSKL_TAME ] == 0 )
    //		return;
    if (!pTarget || pTarget->IsDead() || pTarget == lpUnit ||
        pTarget->GetOwner() == lpUnit->GetOwner())
        return;
    if (pTarget->GetSubtypeID() == MOTID_HUMAN)
        return;
    CmdSkill(pTarget, RPGMSKL_TAME, 0, bRun, ACK_HERO_ACK_USE_OBJECT);
}

void CUnitServer::CmdScience(CMapObject *pTarget, int nItemID, bool bRun)
{
    // check for availability of stealing
    // if ( rpgUnitStats.cManualSkills[ RPGMSKL_SCIENCE ] == 0 )
    //	return;
    if (!pTarget) //|| pTarget->IsDead() || pTarget == lpUnit )
        return;
    CmdSkill(pTarget, RPGMSKL_SCIENCE, (DWORD)nItemID, bRun, ACK_HERO_ACK_USE_OBJECT);
}

void CUnitServer::CmdLoot(CUnit *pTarget, bool bRun)
{
    if (!pTarget || !pTarget->IsDead() || pTarget == lpUnit)
        return;
    CmdSkill(pTarget, RPGMSKL_LOOT, 0, bRun, ACK_HERO_ACK_LOOT);
}

bool CUnitServer::HasLeverRingChoice(const SUnitBasicCmd& cmd) const
{
    if(!modLeverRing||!modLeverTarget||!cmd.IsScience()||!cmd.HasPointOfUse()||
        static_cast<CMapObject*>(cmd.pTarget)!=modLeverTarget||cmd.pTarget->GetRTID()!=modLeverId)return false;
    const auto delta=cmd.ptTarget-modLeverPoint;
    return delta.x==0&&delta.y==0&&delta.z==0;
}

void CUnitServer::CmdPlayAnimation(const char *pszAnimation)
{
    const SADEntry *pEntry;
    pEntry = ((CMapObjectManager *)GetUnit()->GetWorld()->GetMapObjectManager())
                 ->GetAnimationEntry(GetUnit()->GetMaskName(), pszAnimation);
    if (!pEntry)
        return;
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.dwParam = pEntry->dwEntryIndex;
    if (pEntry->dwFlags & ADB_STAGE_CYCLE)
        nextCommand.cmd = UC_PLAYANIMCYCLE;
    else
        nextCommand.cmd = UC_PLAYANIM;
    nextCommand.bDoItFast = false;
}

void CUnitServer::CmdUseTrap(int nQItemNum)
{
    CancelScriptWindPending();
    nextCommand.Clear();
    nextCommand.cmd = UC_TRAP;
    nextCommand.nQSpellNum = nQItemNum;
    nextCommand.bDoItFast = false;
}

void CUnitServer::InterruptCommand()
{
    L1SetPhase(UL1_NONE);
    level1Command.Clear();
    L1StandStill();
    curCommand.Clear();
    nextCommand.Clear();
    CmdWait();
}
