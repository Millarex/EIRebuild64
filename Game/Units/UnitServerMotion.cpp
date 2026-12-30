#include "StdAfx.h"
#include "UnitServer.h"
#include "../Encounters/ModArenaBoundary.h"
#include "../Diagnostics/CorePerf.h"
#include "../Modding/ModPackage.h"
#include "../Combat/ModAttackTiming.h"
#include "../Combat/NewCombatRules.h"
#include "../Scripting/ModScriptMotion.h"
#include <cmath>
#include <sstream>
#include "../Players/PlayerServer.h"
#include "../Math/RandomGen.h"
// CUnitServer: поиск пути, движение, повороты и состояния уровня L1.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
Navigation::GoalPolicy MoveGoalPolicy(CUnit* unit)
{
    const auto locomotion=unit->GetUserUnitStats()->cLocomotion;
    const bool ground=unit->GetAIClass()!=0&&locomotion!=2&&locomotion!=3;
    return ground||unit->IsHero()?Navigation::GoalPolicy::ClosestReachable:Navigation::GoalPolicy::Exact;
}
bool CUnitServer::LowFindPath(const CPlot3D &ptDest, SAIPath &res, BOOL bFastPath,
                              float fpMaxPathLength, Navigation::GoalPolicy goalPolicy,const Navigation::Location* goalSupport)
{
    CorePerf::Scope coreTiming(CorePerf::FindPath);
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CPlayer *pPlayer = lpUnit->GetOwner();
    if (pPlayer)
        res.bTryAnyPath = false;
    else
        res.bTryAnyPath = true;
    //
    BOOL bSaveFastPath = lpUnit->bNeedFastPath;
    lpUnit->bNeedFastPath = bFastPath;
    const bool journal=lpUnit->IsHero() && &res==&path;
    Navigation::Route detail;
    Navigation::Location targetSupport;
    if(!goalSupport&& &res==&path&&curCommand.IsMove()) {
        if(curCommand.navGoalValid&&std::hypot(curCommand.navGoal.position.x-ptDest.x,curCommand.navGoal.position.y-ptDest.y)<.01f)goalSupport=&curCommand.navGoal;
        else if(auto* player=logic.GetPlayer())if(const auto* point=player->MoveGoal())if(std::hypot(point->x-ptDest.x,point->y-ptDest.y)<.01f) {
            targetSupport.position={point->x,point->y,point->z};goalSupport=&targetSupport;
        }
    }
    if(!goalSupport&& &res==&path&&!curCommand.pTarget.IsEmpty()) {
        if(auto* target=dynamic_cast<CUnit*>(static_cast<CMapObject*>(curCommand.pTarget))){targetSupport=target->navLocation;targetSupport.position=pWS->aiMap.Navigation().Position(target,pWS->aiMap);goalSupport=&targetSupport;}
    }
    bool bFound = pWS->aiMap.NewPath(lpUnit, ptDest, res, fpMaxPathLength,0,goalPolicy,journal?&detail:nullptr,goalSupport);
    lpUnit->bNeedFastPath = bSaveFastPath;
    if(bFound&&journal&&detail.points.size()>1) {
        std::ostringstream points;unsigned turns=0,printed=0;
        for(size_t i=0;i<detail.points.size();++i) {
            const auto& current=detail.points[i];
            if(i&&i+1<detail.points.size()) {
                const auto& a=detail.points[i-1];const auto& b=detail.points[i+1];
                const float ax=current.position.x-a.position.x,ay=current.position.y-a.position.y,
                    bx=b.position.x-current.position.x,by=b.position.y-current.position.y;
                const float lengths=std::hypot(ax,ay)*std::hypot(bx,by);
                if(lengths>1.e-10f&&ax*bx+ay*by>0&&std::abs(ax*by-ay*bx)<.052336f*lengths&&
                    a.area==current.area&&current.area==b.area&&a.surface==current.surface&&current.surface==b.surface)continue;
                ++turns;
            }
            if(printed>=23&&i+1<detail.points.size())continue;
            if(printed++)points<<';';
            points<<current.position.x<<','<<current.position.y<<','<<current.position.z<<'/'<<current.area<<'/'<<current.surface;
        }
        const auto& from=detail.points.front();const auto& to=detail.points.back();
        GameJournal::Event("NAV","route_ready","unit=%d mode=%s pose=%d requested=(%.3f,%.3f) from=(%.3f,%.3f,%.3f) accepted=(%.3f,%.3f,%.3f) length=%.3f planned_cost=%.3f selected_cost=%.3f straight_cost=%.3f straightened=%d polygons=%zu points=%zu bends=%u printed=%u corners=%s",
            lpUnit->GetID(),bFastPath?"flat":"material",int(lpUnit->GetCurrentPose()),ptDest.x,ptDest.y,
            from.position.x,from.position.y,from.position.z,to.position.x,to.position.y,to.position.z,
            detail.length,detail.plannedCost,detail.cost,detail.straightCost,int(detail.straightened),
            detail.corridor.size(),detail.points.size(),turns,printed,GameJournal::Quote(points.str().c_str()).c_str());
    }
    return bFound;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::LowRemoveUnitsForPathFind(CUnitList &units, const CPlot3D &ptDest, bool bGroup)
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CPlayer *pPlayer = lpUnit->GetOwner();
    POSITION pos, oldPos;
    units.RemoveAll();
    if (pPlayer && pPlayer->curInterface == IFACE_MISSION)
    {
        CPlayerServer *pPS = (CPlayerServer *)pPlayer->GetPlayerSpecific();
        if (fabs2(ptDest, lpUnit->GetCP()) > 16)
        {
            pWS->aiMap.GetUnitsNear(ptDest, units, 4);
            for (pos = units.GetHeadPosition(); pos;)
            {
                oldPos = pos;
                CUnit *pUnit = units.GetNext(pos);
                if (!pPS->currentVisible.HasMapObject(pUnit))
                    pWS->aiMap.RemoveObject(pUnit);
                else
                    units.RemoveAt(oldPos);
            }
        }
        // remove allies
        CUnitPtrHashIterator unitIter;
        CUnit *pAlly = unitIter.GetFirst(&pPlayer->unitsUnderControl);
        for (; pAlly; pAlly = unitIter.GetNext())
        {
            if (pAlly == lpUnit)
                continue;
            CUnitServer *pUS = (CUnitServer *)pAlly->GetUnitSpecific();
            bool bRemove = false;
            if (bGroup && pUS->HasMove())
                bRemove = true;
            else if (pUS->logic.GetPlayerLeader() == lpUnit)
                bRemove = true;
            //
            if (bRemove)
            {
                units.AddTail(pAlly);
                theWorldServer.aiMap.RemoveObject(pAlly);
            }
        }
    }
}

/////////////////////////////////////////////////////////////////////////////////////
// !!! Level I of commands execution
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1ChangeWeapon()
{
    if (lpUnit->dwWishWeapon == lpUnit->dwCurrentWeapon)
        return;
    lpUnit->ChangeWeapon(lpUnit->dwWishWeapon);
    // InformFailure( ACK_HERO_REFUSE_CHANGE_WEAPON ); // never called
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1SetPhase(EUnitL1State phase)
{
    /*
            NConsole::game << "unit = " << lpUnit->GetID() << " phase = ";
            switch ( phase )
            {
                    case UL1_MOVE:    NConsole::game << "move" << endl; break;
                    case UL1_ROTATE:  NConsole::game << "rotate" << endl; break;
                    case UL1_IDLE:    NConsole::game << "idle" << endl; break;
                    case UL1_SPECIAL: NConsole::game << "spec" << endl; break;
                    case UL1_SPECIAL_CYCLE: NConsole::game << "spec_cycle" << endl; break;
                    case UL1_ATTACK:  NConsole::game << "attack" << endl; break;
                    case UL1_NONE:    NConsole::game << "none" << endl; break;
                    default:          NConsole::game << "crap" << endl; break;
            }*/
    meleeRecoveryTarget = -1;
    eL1State = phase;
    if (phase != UL1_ATTACK)
        lpUnit->RecalcAIParams();
    else
        nAttackParamsSetTime = ((CWorldServer *)GetWorld())->GetSegmentTimeCounter() + 10;
    //
    if (phase != UL1_ATTACK) //&& phase != UL1_SPECIAL )
    {
        CombatFeed::ReadingFinished(lpUnit, reading, false); // дочитанное уже отмечено в UseSpell
        if (!pCastParticle.IsEmpty())
        {
            theWorldServer.RemoveEffect(pCastParticle->GetID());
            pCastParticle = 0;
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StartSuffer()
{
    SL0AnimationSeq suffer;
    ASSERT(!bL1PlayingSuffer);
    if (currentPose.pose == UP_LAY && L1IsMoving())
        return;
    GetSufferAnimation(suffer, nL1SufferDirection, false, false);
    if(suffer.IsEmpty()&&powerHitSuffer)suffer.AddSimple(powerHitSuffer->dwEntryIndex,GetAnimationLength(powerHitSuffer->dwEntryIndex));
    if (!LcCanPlaySuffer(suffer.GetLength()))
        return;
    bL1PlayingSuffer = true;
    L0GetAnimation(sufferAnimationMem);
    L0StartAnimation(suffer);
    L0FreezeMovement(true);
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::CrowdShift(const Navigation::Location& support, int stronger)
{
    if(HasNoCommand()&&!L1IsAttacking()&&currentPose.pose==UP_STAND&&!bL1PlayingSuffer&&!lpUnit->CheckFlag(UNIT_STUN)) {
        if(L1IsMoving())return true;
        // Idle allies take an ordinary short walk, then resume their AI.
        return L1StartMove(CPlot3D(support.position.x,support.position.y,1.e6f),1.e6f,&support);
    }
    if(L1IsAttacking()&&!curCommand.pTarget.IsEmpty()) {
        const auto target=curCommand.pTarget->GetFuturePosition(level1Command.nHitTime);
        const float dx=support.position.x-target.x,dy=support.position.y-target.y;
        if(dx*dx+dy*dy>=level1Command.fpHitDist2)return false;
    }
    if(!crowdSlide.Active())
        GameJournal::Event("NAV","body_slide","unit=%d stronger=%d to=(%.3f,%.3f) attacking=%d %s",lpUnit->GetID(),stronger,support.position.x,support.position.y,
                           int(L1IsAttacking()),static_cast<CWorldServer*>(GetWorld())->aiMap.Navigation().Whereabouts(lpUnit).c_str());
    crowdSlide.Begin(support);
    crowdStronger=stronger;
    return true;
}
void CUnitServer::CrowdSlideStep()
{
    auto& map=static_cast<CWorldServer*>(GetWorld())->aiMap;
    auto& nav=map.Navigation();
    const auto from=nav.Position(lpUnit,map);
    const auto to=crowdSlide.Next(from);
    Navigation::Location support;
    const CPlot3D point(to.x,to.y,lpUnit->GetCP().z);
    Navigation::BodyPolicy bodies;bodies.ignored[0]=crowdStronger;bodies.count=1;
    const bool moved=nav.Step(lpUnit,from,to,support)&&
               !map.CheckCircleCollision(lpUnit,point,&support,true,&bodies)&&
               map.MoveObject(lpUnit,CPlot3D(support.position.x,support.position.y,point.z));
    if(moved)lpUnit->navLocation=support;
    else crowdSlide.Stop();
    // Preserve commands and attack timing. A displaced walker replans at the end.
    if(L1IsMoving()) {
        path.navigationPending=true;
        path.curSegment.SetStartPos(lpUnit->GetCP(),-lpUnit->GetYAxis(),GetWorldBase()->GetSegmentTimeCounter());
    } else path.curSegment.RelocateStart(lpUnit->GetCP());
    lpUnit->SetUpdateMask(CMapObject::VLD_MASK_POSROT);
    lpUnit->LowNewRoute();
}
bool CUnitServer::CrowdDestination(Navigation::Point goal,float maxLength,Navigation::Location& result)
{
    auto& nav=static_cast<CWorldServer*>(GetWorld())->aiMap.Navigation();
    CMapObject* object=curCommand.pTarget;
    if(object&&!curCommand.IsMove()) {
        const float reach=GetHitDist(curCommand);
        // MoveToTarget owns attack positions. Let NewPath retain the original reach.
        if(object->WhoAmI()==HPC_UNIT&&!curCommand.HasPointOfUse())return false;
        const auto cp=object->GetCP();
        const Navigation::Point center=curCommand.HasPointOfUse()?goal:Navigation::Point{cp.x,cp.y,goal.z};
        return nav.FreePosition(lpUnit,center,0,reach,maxLength,result);
    }
    auto& map=static_cast<CWorldServer*>(GetWorld())->aiMap;
    Navigation::Location support;nav.Support(lpUnit,goal,support);
    auto* blocker=map.CheckCircleCollision(lpUnit,CPlot3D(goal.x,goal.y,lpUnit->GetCP().z),&support,false);
    const float outer=nav.CollisionRadius(lpUnit)+(blocker?nav.CollisionRadius(blocker):nav.CollisionRadius(lpUnit))+AITile2Meter(1.f);
    return nav.FreePosition(lpUnit,goal,0,outer,maxLength,result);
}
void CUnitServer::L1StandStill()
{
    path.Clear();
    if (path.curSegment.SetStartPos(lpUnit->GetCP(), -lpUnit->GetYAxis(),
                                    GetWorldBase()->GetSegmentTimeCounter()))
        lpUnit->LowNewRoute();
    LowSetMoving(FALSE);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StopMovement(bool bFailed)
{
    detourRetry = {};
    navigationRejects=navigationWait=0;
    static_cast<CWorldServer*>(GetWorld())->aiMap.Navigation().Stop(lpUnit->GetID());
    if(path.curSegment.GetMoveType()==CAIFullRoute::Rotate) {
        const auto facing=-lpUnit->GetYAxis();
        if (RuntimeDiagnostics::Enabled()) GameJournal::Event("UNIT", "turn_finished","unit=%d failed=%d requested=%.6f actual=%.6f",
                           lpUnit->GetID(),int(bFailed),std::atan2(curCommand.ptTarget.y,curCommand.ptTarget.x),std::atan2(facing.y,facing.x));
    }
    L1StandStill();
    L1SetPhase(UL1_NONE);
    bL1MovementFailed = bFailed;
    if(HasNoCommand()) { L0Freeze(false);L0StartAnimation(*GetIdleAnimation()); }
}
/////////////////////////////////////////////////////////////////////////////////////
// start rotate animation - depends on previous L1 state
void CUnitServer::L1StartRotateAnimation()
{
    switch (eL1State)
    {
    case UL1_MOVE:
    case UL1_ROTATE:
        break;
    case UL1_IDLE:
        break;
    default: {
        // здесь по идее должна использоватся анимация поворота
        L0StartAnimation(*GetIdleAnimation());
    }
    break;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// начался новый сегмент пути, выставляется начальная анимация поворота для него
void CUnitServer::L1NewPathSegment()
{
    lpUnit->LowNewRoute();
    L1StartRotateAnimation();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::CancelScriptWindPending()
{
    if(scriptWindActive&&ModScriptMotion::Read(*lpUnit,"WindAttack","pending")!=0)
        ModScriptMotion::Set(*lpUnit,"WindAttack","pending",0);
}
void CUnitServer::SetScriptWindAttack(float mode)
{
    if((mode!=0&&mode!=1)||!ModInvincible::UnitValid(lpUnit)||!theWorldServer.GetPlayer(0))return;
    auto* player=logic.GetPlayer();
    if(mode==1&&(!player||lpUnit->IsDead()))return;
    if(mode==0&&ModScriptMotion::Read(*lpUnit,"WindAttack","enabled")!=1)return;
    scriptWindActive=true;ModScriptMotion::Set(*lpUnit,"WindAttack","enabled",mode);
    if(mode==1)ModScriptMotion::Set(*lpUnit,"WindAttack","tick",float(GetWorldBase()->GetSegmentTimeCounter()));
    ProcessScriptWindAttack();
}
bool CUnitServer::ProcessScriptWindAttack()
{
    if(!scriptWindActive)return false;
    using namespace ModScriptMotion;
    const bool pending=Read(*lpUnit,"WindAttack","pending")==1;
    auto clear=[&](){if(pending)Set(*lpUnit,"WindAttack","pending",0);};
    const float age=float(GetWorldBase()->GetSegmentTimeCounter())-Read(*lpUnit,"WindAttack","tick");
    const bool armed=Read(*lpUnit,"WindAttack","enabled")==1&&age>=0&&age<=3&&!lpUnit->IsDead();
    if(!armed){scriptWindActive=false;Set(*lpUnit,"WindAttack","enabled",0);}
    auto* player=logic.GetPlayer();auto* target=logic.GetCurrentTarget();
    if(!player||!player->WindAttackIntent()||!logic.IsAttacking()){clear();return false;}
    if(!target||target->IsInvalid()||target->IsDead()) {
        clear();if(pending){CmdWait();player->DoStop(logic);}return false;
    }
    const unsigned targetId=unsigned(target->GetID());
    const bool same=Read(*lpUnit,"WindAttack","targetLo")==float(targetId&65535u)&&Read(*lpUnit,"WindAttack","targetHi")==float(targetId>>16);
    // A native queued order always wins. Only our typed MOVE can be retained.
    const bool fresh=nextCommand.IsAttack()&&nextCommand.pTarget==target;
    if(!nextCommand.IsEmpty()&&!fresh&&!(nextCommand.IsMove()&&nextCommand.windApproach&&pending&&same)){clear();return false;}
    const bool attacking=curCommand.IsAttack()&&curCommand.pTarget==target;
    const float savedHit=Read(*lpUnit,"WindAttack","hit");
    if(pending&&(!std::isfinite(savedHit)||savedHit<0||savedHit>RPGHL_ALL||savedHit!=std::floor(savedHit))){clear();return false;}
    const bool owned=pending&&same&&(curCommand.windApproach||nextCommand.windApproach||
        (curCommand.cmd==UC_IDLE&&nextCommand.IsEmpty()));
    if(!armed) {
        const int hit=int(Read(*lpUnit,"WindAttack","hit"));const bool run=Read(*lpUnit,"WindAttack","run")!=0;
        clear();
        if(owned&&(curCommand.IsMove()||curCommand.IsEmpty()||curCommand.cmd==UC_IDLE)&&(nextCommand.IsEmpty()||nextCommand.windApproach)&&!lpUnit->IsDead())
            CmdAttack(target,ERPGHitLocations(hit),run,2);
        return false;
    }
    if(!fresh&&!attacking&&!owned){clear();return false;}
    const auto& chosen=fresh?nextCommand:curCommand;
    const int hit=(fresh||!owned)?chosen.nQSpellNum:int(Read(*lpUnit,"WindAttack","hit"));
    const bool run=(fresh||!owned)?chosen.bDoItFast:Read(*lpUnit,"WindAttack","run")!=0;
    SUnitBasicCmd test;test.MakeAttack(target);test.nQSpellNum=hit;
    if(CanAttackFrom(test,lpUnit->GetCP())) {
        clear();if(owned&&!fresh&&!attacking)CmdAttack(target,ERPGHitLocations(hit),run,2);return false;
    }
    if(fresh||!owned) {
        auto dest=target->GetCP();Navigation::Location support;const Navigation::Location* goal=nullptr;
        const bool bodyMelee=target->WhoAmI()==HPC_UNIT&&!HasRangedAttack()&&GetCurrentWeaponType()!=RPGWST_MAGIC;
        if(bodyMelee) {
            if(!static_cast<CWorldServer*>(GetWorld())->aiMap.Navigation().AttackPosition(lpUnit,static_cast<CUnit*>(target),{dest.x,dest.y,0},GetHitDist(test),1.e6f,support)){clear();return false;}
            dest.x=support.position.x;dest.y=support.position.y;goal=&support;
        } else if(auto* targetUnit=dynamic_cast<CUnit*>(target)){support=targetUnit->navLocation;goal=&support;}
        CmdMoveTo(dest,run,false,1.e6f,goal);nextCommand.windApproach=true;
        Set(*lpUnit,"WindAttack","targetLo",float(targetId&65535u));Set(*lpUnit,"WindAttack","targetHi",float(targetId>>16));
        Set(*lpUnit,"WindAttack","hit",float(hit));Set(*lpUnit,"WindAttack","run",run?1.f:0.f);Set(*lpUnit,"WindAttack","pending",1);
    }
    return true;
}
bool CUnitServer::TurnScriptPath(float radians)
{
    if(!path.curSegment.IsMoving()||path.navigationPending||!std::isfinite(radians)||std::abs(radians)<.0000001f)return false;
    auto& map=static_cast<CWorldServer*>(GetWorld())->aiMap;
    const auto origin=lpUnit->GetCP(),oldGoal=path.ptDestination;
    const double c=std::cos(double(radians)),s=std::sin(double(radians));
    auto turn=[&](float& x,float& y,float px,float py){const double dx=double(x)-px,dy=double(y)-py;x=float(px+c*dx-s*dy);y=float(py+s*dx+c*dy);};
    auto goal=oldGoal;turn(goal.x,goal.y,origin.x,origin.y);
    if(!std::isfinite(goal.x)||!std::isfinite(goal.y)||goal.x<0||goal.y<0||!map.TileInBounds(Float2AITile(goal.x),Float2AITile(goal.y)))return false;
    const float x=Meter2AITile(origin.x),y=Meter2AITile(origin.y);
    path.curSegment.Turn(x,y,radians);path.toGo.Turn(x,y,radians);
    turn(path.ptFinish.x,path.ptFinish.y,x,y);path.ptDestination=goal;
    const float height=path.navigationGoal.position.z;
    path.navigationGoal={};path.navigationGoal.position={goal.x,goal.y,height};path.navigationTurned=true;
    if(curCommand.IsMove()&&curCommand.pTarget.IsEmpty()) {
        turn(curCommand.ptTarget.x,curCommand.ptTarget.y,origin.x,origin.y);
        curCommand.navGoal=path.navigationGoal;curCommand.navGoalValid=true;
        // A player motivation may already contain a newly queued click.
        if(nextCommand.IsEmpty())if(auto* player=logic.GetPlayer())player->TurnMoveGoal(oldGoal,goal);
    }
    navigationWait=navigationRejects=0;map.Navigation().Stop(lpUnit->GetID());lpUnit->LowNewRoute();return true;
}
bool CUnitServer::RestoreNavigation(bool invalidate)
{
    ModScriptMotion::RestoreMovement(*lpUnit);
    scriptWindActive=ModScriptMotion::Read(*lpUnit,"WindAttack","enabled")==1;
    if(scriptWindActive&&ModScriptMotion::Read(*lpUnit,"WindAttack","pending")==1&&logic.IsAttacking()) {
        auto* player=logic.GetPlayer();auto* target=logic.GetCurrentTarget();
        if(player&&player->WindAttackIntent()&&target&&!target->IsInvalid()&&
           ModScriptMotion::Read(*lpUnit,"WindAttack","targetLo")==float(unsigned(target->GetID())&65535u)&&
           ModScriptMotion::Read(*lpUnit,"WindAttack","targetHi")==float(unsigned(target->GetID())>>16)) {
            if(curCommand.IsMove())curCommand.windApproach=true;
            if(nextCommand.IsMove())nextCommand.windApproach=true;
        }
    }
    if(invalidate){navigationRejects=navigationWait=0;path.excludeVertices.RemoveAll();}
    if(!path.curSegment.IsMoving()&&!path.navigationPending)return true;
    auto* world=static_cast<CWorldServer*>(GetWorld());auto goal=path.ptDestination;
    if(distanceXY2(lpUnit->GetCP(),goal)<.0009f) {
        path.CreateStand(lpUnit);L1SetPhase(UL1_NONE);lpUnit->LowNewRoute();return true;
    }
    if(!lpUnit->navLocation.surface||!world->aiMap.NewPath(lpUnit,goal,path)) {
        // A derived route may become unavailable after world reconstruction.
        // Keep the loaded unit, stop this move; a new command can request a path.
        path.CreateStand(lpUnit);L1SetPhase(UL1_NONE);
    }
    lpUnit->LowNewRoute();return true;
}
void CUnitServer::L1ExecMove()
{
    CorePerf::Scope coreTiming(CorePerf::MoveCollisions);
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    CPlot3D pos, vec;
    float fpSpeed;
    bool bMoved, bSegmentFinished, bRotating;
    EAILock lock;
    bool bConvertLocks = false, bPathFound;
    int nTime = pWS->GetSegmentTimeCounter();
    CAIFullRoute &segment = path.curSegment;
    if (crowdSlide.Active()) return; // makes way for a stronger ally, the route waits

    auto canWait = [&]() {
        if (!nextCommand.IsEmpty() || !(curCommand.IsMove() || curCommand.IsSkill()) ||
            path.navigationTurned || curCommand.windApproach) return false;
        return lpUnit->GetOwner() != nullptr;
    };
    auto pauseRoute = [&]() {
        segment.Freeze(1);
        lpUnit->SetUpdateMask(CMapObject::VLD_MASK_ROUTE);
        L0Freeze(false);
        LowSetMoving(FALSE);
        L0StartAnimation(*GetIdleAnimation());
        bL1MoveAnimationSet=false;
    };
    // Stops in mid-step: such waits last a few ticks, a change to the idle pose would flicker.
    // L0Segment shifts the route and the animation of a frozen unit.
    auto holdStep = [&]() {
        if (rpgUnitStats.dwLocomotion == 2 || rpgUnitStats.dwLocomotion == 3)
            L0FreezeMovement(true);
        else
            L0Freeze(true);
        LowSetMoving(FALSE);
    };
    if (detourRetry.attempts) {
        const auto action = detourRetry.Decide(unsigned(nTime),canWait());
        if (action == Navigation::DetourRetry::Action::Cancel) {
            L1StopMovement(nextCommand.IsEmpty());
            return;
        }
        if (action == Navigation::DetourRetry::Action::Wait) {
            pauseRoute();
            return;
        }
    }

    NavigationWorld::Movement movement;
    const auto from=pWS->aiMap.Navigation().Position(lpUnit,pWS->aiMap);
    const bool accepted=pWS->aiMap.Navigation().Move(lpUnit,path,float(nTime),navigationWait,movement);
    pos=lpUnit->GetCP();pos.x=movement.support.position.x;pos.y=movement.support.position.y;
    vec=CPlot3D(movement.direction.x,movement.direction.y,0);
    bRotating=movement.rotating;bSegmentFinished=movement.finished;fpSpeed=movement.speed;

    if (!accepted && movement.blocker >= 0 && !movement.boundaryBlocked &&
        detourRetry.Schedule(unsigned(nTime),canWait())) {
        GameJournal::Event("NAV","queue_retry","unit=%d blocker=%d retry=%u tick=%d %s",
                           lpUnit->GetID(),movement.blocker,detourRetry.attempts,nTime,pWS->aiMap.Navigation().Whereabouts(lpUnit).c_str());
        pauseRoute();
        return;
    }
    if(movement.following) {
        holdStep();
        return;
    }
    if(movement.waiting) {
        pauseRoute();
        if(navigationWait==1)GameJournal::Event("NAV","queue_wait","unit=%d blocker=%d %s",lpUnit->GetID(),movement.blocker,pWS->aiMap.Navigation().Whereabouts(lpUnit).c_str());
        return;
    }

    if (!bRotating && !bL1MoveAnimationSet)
    {
        L0StartAnimation(*GetMoveAnimation());
        bL1MoveAnimationSet = true;
    }
    if (nL1SufferDirection != -1)
    {
        if (bRotating)
        {
            L1StartSuffer();
            return;
        }
        else
        {
            // check if current animation is suffer then ignore new suffer
            if (!L0IsPlayingSuffer())
            {
                // set animation to suffermove + move
                SL0AnimationSeq move, suffer;
                GetMoveAnimation(move);
                GetSufferAnimation(suffer, nL1SufferDirection, false, true);
                suffer += move;
                L0StartAnimation(suffer);
            }
        }
    }

    auto support=movement.support;
    if(!accepted) {
        if(movement.boundaryBlocked){StopEncounterMovement();return;}
        if(path.navigationTurned) {
            // A wind-turned route must stop here, never find a way around a wall.
            const auto stop=lpUnit->GetCP();const auto oldGoal=path.ptDestination;
            if(curCommand.IsMove()&&curCommand.pTarget.IsEmpty()) {
                curCommand.ptTarget.x=stop.x;curCommand.ptTarget.y=stop.y;
                if(nextCommand.IsEmpty())if(auto* player=logic.GetPlayer())player->TurnMoveGoal(oldGoal,stop);
            }
            L1StopMovement(false);path.CreateStand(lpUnit);path.ptDestination=stop;
            lpUnit->SetUpdateMask(CMapObject::VLD_MASK_POSROT);lpUnit->LowNewRoute();return;
        }
        if(movement.blocker>=0) {
            GameJournal::Event("NAV","queue_stopped","unit=%d blocker=%d reason=no_detour goal=(%.3f,%.3f) %s",lpUnit->GetID(),movement.blocker,path.ptDestination.x,path.ptDestination.y,pWS->aiMap.Navigation().Whereabouts(lpUnit).c_str());
            L1StopMovement(true);L0Freeze(false);L0StartAnimation(*GetIdleAnimation());return;
        }
        path.ClearCalcedPath();
        if(++navigationRejects>1) {
            pWS->aiMap.Navigation().RejectMovement(lpUnit,from,path.navigationGoal.position);
            GameJournal::Event("NAV","step_replan","unit=%d result=stopped reason=repeated_rejection",lpUnit->GetID());
            L1StopMovement(true);L0Freeze(false);L0StartAnimation(*GetIdleAnimation());return;
        }
        bool replanned=LowFindPath(path.ptDestination,path,lpUnit->bNeedFastPath,path.ptDestination.z);
        // Reject an unchanged first movement immediately; rebuilding the same
        // path every tick otherwise leaves a permanently running animation.
        if(replanned)for(POSITION i=path.curSegment.route.route.GetHeadPosition();i;) {
            const auto& node=path.curSegment.route.route.GetNext(i);
            Navigation::Point next{AITile2Meter(node.point.x),AITile2Meter(node.point.y),from.z};
            const float length=std::hypot(next.x-from.x,next.y-from.y);if(length<.001f)continue;
            const float fraction=(std::min)(1.f,.05f/length);next.x=from.x+(next.x-from.x)*fraction;next.y=from.y+(next.y-from.y)*fraction;
            Navigation::Location probe;replanned=pWS->aiMap.Navigation().Step(lpUnit,from,next,probe,&path.curSegment.route);break;
        }
        GameJournal::Event("NAV","step_replan","unit=%d result=%s",lpUnit->GetID(),replanned?"ready":"stopped");
        if(replanned)L1NewPathSegment();else {
            pWS->aiMap.Navigation().RejectMovement(lpUnit,from,path.navigationGoal.position);
            L1StopMovement(true);
        }
        return;
    }
    if(movement.replanned){
        if(!shownPath.Matches(path.ptDestination.x,path.ptDestination.y))
            ShowFoundMovePath(path,true);
        L1NewPathSegment();
        return;
    }
    L0Freeze(false);bMoved=true;
    lock=bMoved?AI_LOCK_NO:AI_LOCK_DYNAMIC;
    // юнит вступил в дерьмо, а может он мог бы это избежать ??! - repath in this case
    if (eL1State == UL1_MOVE && pWS->aiMap.IsDangerous(pos) &&
        segment.GetStartSegment() < pWS->aiMap.GetLastDangerAddTime())
    {
        if (!IsAggressive())
        {
            // simulate static lock
            bMoved = false;
            lock = AI_LOCK_STATIC;
        }
    }
    if (bMoved)
    {
        bMoved = pWS->aiMap.MoveObject(
            lpUnit,
            pos); // SetCP( pos ); setcp нельзя использовать, теперь только aimap::moveobject
        if(bMoved) {
            lpUnit->navLocation=support;
            if(std::hypot(support.position.x-from.x,support.position.y-from.y)>.001f) {
                navigationRejects=0;
                detourRetry={};
            }
        }
        else lock=AI_LOCK_STATIC;
        ASSERT(bMoved);
    }
    if (!bMoved && path.navigationTurned) {
        L1StopMovement(false);path.CreateStand(lpUnit);lpUnit->LowNewRoute();return;
    }
    if (!bMoved)
    {
        // юнит не может двигатся дальше по различным причинам
        switch (lock)
        {
        case AI_LOCK_NO:
            ASSERT(0 && "Incorrect failure of CAIMap::MoveObject");
            break;
        case AI_LOCK_STATIC:
            // создадим новый путь, чтобы обойти возникшее вдруг препятствие
            // если нам помешал динамический блок от более медленного юнита обойдем его
            if (bConvertLocks)
            {
                pWS->aiMap.RemoveObject(lpUnit);
                pWS->aiMap.ConvertLocks(pos, TRUE);
                pWS->aiMap.AddObject(lpUnit);
            }
            path.ClearCalcedPath();
            bPathFound = LowFindPath(path.ptDestination, path, lpUnit->bNeedFastPath,
                                     path.ptDestination.z);
            if (bConvertLocks)
            {
                pWS->aiMap.RemoveObject(lpUnit);
                pWS->aiMap.ConvertLocks(pos, FALSE);
                pWS->aiMap.AddObject(lpUnit);
            }
            if (bPathFound)
                L1NewPathSegment();
            else
                L1StopMovement(path.bRouteFailed == TRUE);
            break;
        case AI_LOCK_DYNAMIC:
            // подождем, пока динамический лок от движущегося юнита снимут
            holdStep();
            break;
        }
    }
    else
    {
        // юнит продолжает путь
        LowSetMoving(eL1State == UL1_MOVE);
        lpUnit->SetOrientationXY(vec);
        if (bSegmentFinished)
        {
            if (path.IsPathFinished())
            {
                L1StopMovement(path.bRouteFailed == TRUE);
            }
            else
            {
                if (!pWS->aiMap.ContinuePath(lpUnit, path))
                    L1StopMovement(false);
                else
                    L1NewPathSegment();
            }
        }
    }
    // run state processing (here we determine if unit is running or not)
    if (!lpUnit->bMoving)
        return;
    if(auto* rider=lpUnit->MountedRider())wishPose.bRun=rider->GetShowPose()==UP_RUN;
    if (currentPose.pose != UP_STAND || wishPose.pose != UP_STAND)
        return;
    // В новом бою бег бесплатный, за него платит только остановленное восстановление.
    if (!NewCombat::Enabled() && currentPose.bRun && lpUnit->GetOwner() && !lpUnit->GetOwner()->bGod &&
        theWorldServer.curInterface != IFACE_BASE)
    {
        // вычтем ману за трудоемкие усилия по передвижению бегом у юнитов под управлением игрока :)
        SRPGCommonStats &stats = *GetMapObjectServer()->GetRPGStats();
        if (stats.ssMP.fpCurrent == 0)
        {
            wishPose.bRun = 0;
            LowNewWishPose(wishPose.Get());
        }
        else
        {
            ModRuntime::SpendRunningMana(rpgUnitStats, *lpUnit, stats);
            if (stats.ssMP.fpCurrent < 0)
            {
                InformFailure(ACK_HERO_NOTIFY_OUT_OF_STAMINA);
                stats.ssMP.fpCurrent = 0;
                wishPose.bRun = 0;
                LowNewWishPose(wishPose.Get());
            }
            AddUpdateMask(CMapObject::VLD_MASK_STATS);
        }
    }
    L1CheckRun();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1CheckRun()
{
    CWorldServer *pWS = (CWorldServer *)GetWorld();

    ECanRun ecr = rpgUnitStats.CanRun(true);
    if (ecr != ECR_CAN_RUN && wishPose.WantRun())
    {
        InformFailure(ecr == ECR_INJURED ? ACK_HERO_REFUSE_CANT_RUN_INJURED
                                         : ACK_HERO_REFUSE_CANT_RUN_OVERLOADED);
        if (curCommand.bDoItFast)
            curCommand.bDoItFast = false;
        wishPose.bRun = 0;
        LowNewWishPose(wishPose.Get());
    }
    if (currentPose.bRun)
    {
        if (!wishPose.WantRun() || !pWS->aiMap.CanRun(lpUnit) || (ecr != ECR_CAN_RUN))
        {
            nL1RunFailCounter++;
            if (nL1RunFailCounter > 5 || !wishPose.WantRun())
            {
                currentPose.SetRun(0);
                LowNewPose(currentPose.Get());
                lpUnit->RecalcAIParams();
                L1SpeedChanged();
            }
        }
        else
            nL1RunFailCounter = 0;
    }
    else
    {
        SRPGCommonStats &stats = *GetMapObjectServer()->GetRPGStats();
        CPlayer *pOwner = lpUnit->GetOwner();
        BOOL bGod = pOwner ? pOwner->bGod : 1;
        if (currentPose.pose == UP_STAND && wishPose.WantRun() &&
            (bGod || NewCombat::Enabled() || stats.ssMP.fpCurrent > 0) && pWS->aiMap.CanRun(lpUnit) && (ecr == ECR_CAN_RUN))
        {
            nL1RunFailCounter = 0;
            currentPose.SetRun(1);
            LowNewPose(currentPose.Get());
            lpUnit->RecalcAIParams();
            L1SpeedChanged();
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::L1StartMove(const CPlot3D &ptTarget, float fpMaxPathLength, const Navigation::Location *goalSupport)
{
    const auto boundary=ModArena::MovementBoundary(lpUnit);
    const auto current=lpUnit->GetCP();
    if(!boundary.Goal({current.x,current.y,current.z},{ptTarget.x,ptTarget.y,ptTarget.z})){StopEncounterMovement();return false;}
    CWorldServer *pWS = (CWorldServer *)GetWorld();

    L1CheckRun();
    bL1SpeedChanged = false;
    bL1MovementFailed = false;
    path.Clear();
    const auto goalPolicy=curCommand.cmd==UC_MOVETO?MoveGoalPolicy(lpUnit):Navigation::GoalPolicy::Exact;
    auto retreat=std::move(preparedRetreat);
    auto& nav=pWS->aiMap.Navigation();
    if (curCommand.IsMove() && !retreat.points.empty() &&
        retreat.Valid(nav.Position(lpUnit,pWS->aiMap),{ptTarget.x,ptTarget.y,0},nav.Generation()))
        pWS->aiMap.InstallRetreat(lpUnit,retreat,path);
    else if (!LowFindPath(ptTarget, path, lpUnit->bNeedFastPath, fpMaxPathLength,goalPolicy,goalSupport))
    {
        bL1MoveAnimationSet = false;
        if(boundary.Active()){StopEncounterMovement();return false;}
        L1StopMovement(path.bRouteFailed == TRUE);
        return false;
    }
    if(!path.curSegment.IsMoving()&&!path.navigationPending) {
        // Already at the nearest reachable point: successful no-op, not a
        // refusal and not a standing segment left in the movement phase.
        const auto accepted=path.ptDestination;
        L1StopMovement(false);path.CreateStand(lpUnit);path.ptDestination=accepted;return true;
    }
    path.ptDestination.z = fpMaxPathLength;
    nL1RunFailCounter = 0;
    L1NewPathSegment();
    L1SetPhase(UL1_MOVE);
    if (bL1MoveAnimationSet)
    {
        SL0AnimationSeq move(*GetMoveAnimation()), tek;
        L0GetAnimation(tek);
        if (tek.animations.GetSize() != 1 || move.animations.GetSize() != 1 ||
            tek.GetCycleId(0) != move.GetCycleId(0))
            L0StartAnimation(move);
    }
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1SpeedChanged()
{
    bL1SpeedChanged = true;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StartRotate(const CPlot3D &vecDest, float fpAngSpeed)
{
    ASSERT(L1IsInterruptable());
    CWorldServer *pWS = (CWorldServer *)GetWorld();

    path.CreateRotation(pWS->GetSegmentTimeCounter(), lpUnit, vecDest, fpAngSpeed);
    lpUnit->LowNewRoute();
    L1StartRotateAnimation();
    L1SetPhase(UL1_ROTATE);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StartIdle()
{
    ASSERT(L1IsInterruptable());
    if (eL1State == UL1_IDLE)
        return;
    SL0AnimationSeq *pIdle = GetIdleAnimation();
    if (!level0Animation.IsSame(*pIdle))
    {
        // художники запретили это делать: make idle start from random position
        // теперь должно стартовать со случайной позиции только во время старта игры
        if (level0Animation.IsEmpty() && level0Animation.nStartSegment == -1)
            pIdle->nStartSegment = GetWorldBase()->GetSegmentTimeCounter() - random.Get(0, 50);
        L0StartAnimation(*pIdle);
    }

    L1StandStill();
    L1SetPhase(UL1_IDLE);
}
/////////////////////////////////////////////////////////////////////////////////////
// сбросить текущее состояние L1 для смены позы (для правильного выбора анимации поворота)
void CUnitServer::L1ResetState()
{
    L1StandStill();
    L1SetPhase(UL1_NONE);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StartSpecial(SL0AnimationSeq animation)
{
    L1SetPhase(UL1_SPECIAL);
    L0StartAnimation(animation);
    L1StandStill();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1StartSpecialCycle(SL0AnimationSeq animation)
{
    ASSERT(L1IsInterruptable());
    L1SetPhase(UL1_SPECIAL_CYCLE);
    L0StartAnimation(animation);
    L1StandStill();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1NeedPlaySuffer(int nSufferDirection)
{
    if (bL1PlayingSuffer)
        return;
    nL1SufferDirection = nSufferDirection;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L1Segment()
{
    CorePerf::Scope coreTiming(CorePerf::L1);
    L0FreezeMovement(false);
    L0Freeze(false);
    // перепроверим атаку
    if (eL1State == UL1_ATTACK && !LcRecheckAttack()) {
        auto* mod = ModRuntime::Current();
        if (ModAttackTiming::CancelFailedRecheck(mod && mod->CombatSetting("DisableRunaway") != 0))
            L1CancelAttack();
    }
    if (crowdSlide.Active()) CrowdSlideStep();
    // а не застанили ли нас ?
    if (lpUnit->CheckFlag(UNIT_STUN))
    {
        L0Freeze(true);
        nL1SufferDirection = -1;
        return;
    }
    if (bL1PlayingSuffer)
    {
        if (L0HasAnimation())
        {
            L0FreezeMovement(true);
            nL1SufferDirection = -1;
            return;
        }
        // suffer is over
        L0StartAnimation(sufferAnimationMem);
        bL1PlayingSuffer = false;
    }
    switch (eL1State)
    {
    case UL1_ROTATE:
        L1ChangeWeapon();
        L1ExecMove();
        break;
    case UL1_MOVE:
        L1ChangeWeapon();
        if (bL1SpeedChanged)
        {
            if(path.navigationTurned) {
                lpUnit->walker.RestartAt(path.curSegment,lpUnit,GetWorldBase()->GetSegmentTimeCounter()-1);
                bL1SpeedChanged=false;lpUnit->LowNewRoute();
            } else if (!L1StartMove(path.ptDestination, path.ptDestination.z))
                break;
        }
        L1ExecMove();
        break;
    case UL1_SPECIAL:
        if (!L0HasAnimation())
        {
            L1SetPhase(UL1_NONE);
            if (animCallback)
            {
                animCallback(lpUnit);
                LcSegment(); // CRAP for continous animations
            }
        }
        break;
    case UL1_SPECIAL_CYCLE:
    case UL1_IDLE:
        L1ChangeWeapon();
        if (nL1SufferDirection != -1)
            L1StartSuffer();
        break;
    case UL1_ATTACK:
        L1ExecAttack();
        break;
    }
    nL1SufferDirection = -1;
}
