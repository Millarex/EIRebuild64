#include "StdAfx.h"
#include "../Save/SaveSchema.h"
static const char LOCAL_FILE[] = __FILE__;
//////////////////////////////////////////////////////////////////////////////////////
#include "aiRoute.h"
#include "../Formats/mapFormat.h"
#include "../Math/Spline.h"

#include "../Net/NetUpdate.h"
#include "../Core/GameBase.h"
#include "../World/World.h"
#include "../World/WorldServer.h"
#include "../Units/Unit.h"
// #include "console.h"
/**********************************************************************
 *<
        FILE: aiRoute.cpp

        DESCRIPTION:  Route of unit implementation

        CREATED BY: Ivanov Evgeny

 *>	Copyright (c) 1998, Nival Enterntainemnt
 **********************************************************************/

//////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
//////////////////////////////////////////////////////////////////////////////////////
// SRouteUnit &&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&
namespace {
CPlot2D TurnPoint(CPlot2D p,float x,float y,float radians) {
    const double c=std::cos(double(radians)),s=std::sin(double(radians)),dx=double(p.x)-x,dy=double(p.y)-y;
    return CPlot2D(float(x+c*dx-s*dy),float(y+s*dx+c*dy));
}
}
void CAIRoute::Turn(float x,float y,float radians) {
    for(POSITION at=route.GetHeadPosition();at;) {
        auto& node=route.GetNext(at);node.point=TurnPoint(node.point,x,y,radians);
        node.nX=short(std::floor(node.point.x));node.nY=short(std::floor(node.point.y));
        // supportZ is a height hint, not an address. The guard resolves each
        // actual step from the actor's current Nav64 polygon on this floor.
    }
}
void CAIFullRoute::Turn(float x,float y,float radians) {
    start=TurnPoint(start,x,y,radians);fpStartAngle+=radians;
    if(IsMoving()) {auto end=TurnPoint(CPlot2D(walk.fpFinishX,walk.fpFinishY),x,y,radians);walk.fpFinishX=end.x;walk.fpFinishY=end.y;route.Turn(x,y,radians);}
}
void CAIFullRoute::Face(float heading) {
    fpStartAngle=heading;
    if(moveType==Rotate)rotate.fpFinalAngle=heading;
    if(moveType==AttackPoint)attack1.fpFinalAngle=heading;
}
SRouteUnit SRouteUnit::Move(EAIDirection dir)
{
    switch (dir)
    {
    case DOWNLEFT:
        return SRouteUnit(wX - 1, wY - 1);
    case DOWN:
        return SRouteUnit(wX, wY - 1);
    case DOWNRIGHT:
        return SRouteUnit(wX + 1, wY - 1);
    case RIGHT:
        return SRouteUnit(wX + 1, wY);
    case LEFT:
        return SRouteUnit(wX - 1, wY);
    case UPLEFT:
        return SRouteUnit(wX - 1, wY + 1);
    case UP:
        return SRouteUnit(wX, wY + 1);
    case UPRIGHT:
        return SRouteUnit(wX + 1, wY + 1);
    }
    ASSERT("Wrong dir" && FALSE);
    return *this;
}

//////////////////////////////////////////////////////////////////////////////////////
// CAIRoute &&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&
//////////////////////////////////////////////////////////////////////////////////////
void CAIRoute::Copy(const CAIRoute &src)
{
    POSITION pos = src.route.GetHeadPosition();
    while (pos)
    {
        route.AddTail(src.route.GetNext(pos));
    }
}

//////////////////////////////////////////////////////////////////////////////////////
CAIRoute CAIRoute::Invert()
{
    CAIRoute res;
    POSITION pos = route.GetHeadPosition();
    while (pos)
    {
        res.route.AddHead(route.GetNext(pos));
    }
    return res;
}

//////////////////////////////////////////////////////////////////////////////////////
void CAIRoute::EraseDuplicates()
{
    bool have=false;CPlot2D previous;
    for(POSITION pos=route.GetHeadPosition();pos;) {
        POSITION current=pos;auto& node=route.GetNext(pos);
        bool duplicate=have&&Distance(previous,node.point)<.0001f;
        previous=node.point;have=true;if(duplicate)route.RemoveAt(current);
    }
}
//////////////////////////////////////////////////////////////////////////////////////
BOOL CAIRoute::Is8Connected()
{
    POSITION pos = route.GetHeadPosition();
    while (pos)
    {
        SRouteUnit &r1 = route.GetNext(pos);
        if (!pos)
            break;
        SRouteUnit &r2 = route.GetAt(pos);
        if (abs(int(r1.wX) - int(r2.wX)) > 1 || abs(int(r1.wY) - int(r2.wY)) > 1)
            return FALSE;
    }
    return TRUE;
}
//////////////////////////////////////////////////////////////////////////////////////
// CRouteWalker &&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&
//////////////////////////////////////////////////////////////////////////////////////
void CRouteWalker::CreateWalkerRoute(CAIFullRoute &route)
{
    line.Clear();fpStartAngle=route.fpStartAngle;fpDeltaAngle=0;
    switch(route.GetMoveType()) {
    case CAIFullRoute::Stand:case CAIFullRoute::Attack:return;
    case CAIFullRoute::AttackPoint:StartRotation(float(cos(route.attack1.fpFinalAngle)),float(sin(route.attack1.fpFinalAngle)),0);return;
    case CAIFullRoute::Rotate:StartRotation(float(cos(route.rotate.fpFinalAngle)),float(sin(route.rotate.fpFinalAngle)),route.rotate.fpAngleSpeed);return;
    case CAIFullRoute::Walk:break;
    default:return;
    }
    // Detour already straightens the corridor. Never spline outside it or round
    // its corners back onto the legacy 0.5 m lattice.
    for(POSITION pos=route.route.route.GetHeadPosition();pos;) {
        const auto& node=route.route.route.GetNext(pos);
        line.Add({AITile2Meter(node.point.x),AITile2Meter(node.point.y),node.supportZ},
                 AITile2Meter((std::max)(.0001f,fpBaseSpeed*node.wSpeed256/N_RT_SPEED)));
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CRouteWalker::StartRotation(float fpX, float fpY, float fpAngSpeed)
{
    float fpAngle;
    if (fpX == 0 && fpY == 0)
    {
        fpDeltaAngle = 0;
        return;
    }
    // если задана угловая скорость, то использовать ее, иначе скорость по умолчанию
    if (fpAngSpeed)
        fpActiveAngularSpeed = fpAngSpeed;
    else
        fpActiveAngularSpeed = fpAngularSpeed;
    fpAngle = float(atan2(fpY, fpX));
    fpDeltaAngle = fpAngle - fpStartAngle;
    while (fpDeltaAngle > FP_PI)
        fpDeltaAngle -= 2 * FP_PI;
    while (fpDeltaAngle < -FP_PI)
        fpDeltaAngle += 2 * FP_PI;
}
//////////////////////////////////////////////////////////////////////////////////////
// получить направление поворота по прошествии fpTime от начала
bool CRouteWalker::GetRotation(float fpTime, CPlot3D &vec)
{
    bool bRv;
    float fpAngle, fpCurTime;
    fpCurTime = fabs(fpDeltaAngle / fpActiveAngularSpeed); // time to rotate
    if (fpTime <= fpCurTime)
    {
        bRv = true;
        fpAngle = fpStartAngle + fpTime * fpActiveAngularSpeed * Sign(fpDeltaAngle);
    }
    else
    {
        bRv = false;
        fpAngle = fpStartAngle + fpDeltaAngle;
    }
    vec.x = float(cos(fpAngle));
    vec.y = float(sin(fpAngle));
    return bRv;
}
//////////////////////////////////////////////////////////////////////////////////////
// NOTE, can be speed up immensely by caching...
bool CRouteWalker::GetPosition(CWorldBase *pWorld, CAIFullRoute &route, float fpTime,
                               bool &bRotating, CPlot3D &pos, CPlot3D &vec, float &fpSpeed,
                               int &nTileX, int &nTileY, float *supportZ)
{
    bool bRv = true;
    nTileX = -1;
    nTileY = -1;
    fpSpeed = 0.1f;
    vec.z = 0;
    bRotating = false;
    if (fpTime < route.nStartSegment)
        fpTime = static_cast<float>(route.nStartSegment);
    pos.x = route.start.x;
    pos.y = route.start.y;
    switch (route.GetMoveType())
    {
    case CAIFullRoute::Stand:
        vec.x = float(cos(route.fpStartAngle));
        vec.y = float(sin(route.fpStartAngle));
        break;
    case CAIFullRoute::Rotate:
        bRotating = true;
        bRv = GetRotation(fpTime - route.nStartSegment, vec);
        // NConsole::game << "time = " << fpTime - route.nStartSegment << "  vec = " << vec.x << ";"
        // << vec.y << endl;
        break;
    case CAIFullRoute::Walk:
    {
        // Где боец был бы через это время с начала маршрута. Настоящую ходьбу ведёт NavigationWorld::Move.
        const float elapsed = fpTime - route.nStartSegment;
        if (line.Empty())
            return false;
        Navigation::Point direction;
        const Navigation::Point begin{AITile2Meter(route.start.x), AITile2Meter(route.start.y), 0};
        const auto at = line.Ahead(begin, elapsed, direction);
        pos.x = Meter2AITile(at.x);
        pos.y = Meter2AITile(at.y);
        vec.x = direction.x;
        vec.y = direction.y;
        fpSpeed = Meter2AITile(line.Speed());
        const auto end = line.End();
        bRv = std::hypot(at.x - end.x, at.y - end.y) > .0001f;
    }
        break;
    case CAIFullRoute::AttackPoint:
        bRotating = GetRotation(fpTime - route.nStartSegment, vec);
        break;
    case CAIFullRoute::Attack: {
        CMapObject *pTarget = pWorld->GetMapObject(route.attack.nTargetID);
        if (pTarget)
        {
            CPlot3D ptTarget;
            if (fpTime > route.attack.nHitSegment)
                ptTarget = pTarget->GetTargetCP();
            else
                ptTarget = pTarget->GetFuturePosition(route.attack.nHitSegment);
            ptTarget.x = Meter2AITile(ptTarget.x);
            ptTarget.y = Meter2AITile(ptTarget.y);
            if (fpTime < route.attack.nTurnFinishSegment &&
                route.attack.nTurnFinishSegment != route.nStartSegment)
            {
                // turn to target so when time will come unit will face the target
                float fpNeedAngle = (float)atan2(ptTarget.y - route.start.y,
                                                 ptTarget.x - route.start.x);
                float fpDAngle = fpNeedAngle - route.fpStartAngle;
                while (fpDAngle > FP_PI)
                    fpDAngle -= 2 * FP_PI;
                while (fpDAngle < -FP_PI)
                    fpDAngle += 2 * FP_PI;
                float fpAngle = route.fpStartAngle +
                                fpDAngle * (fpTime - route.nStartSegment) /
                                    (route.attack.nTurnFinishSegment - route.nStartSegment);
                vec.x = float(cos(fpAngle));
                vec.y = float(sin(fpAngle));
            }
            else
            {
                // unit should be oriented to target, so it is :) (even if target changed its way)
                vec.x = ptTarget.x - route.start.x;
                vec.y = ptTarget.y - route.start.y;
                float fpLeng = (float)sqrt(sqr(vec.x) + sqr(vec.y));
                if (fpLeng != 0)
                    vec *= 1 / fpLeng;
            }
        }
        else
        {
            vec.x = float(cos(route.fpStartAngle));
            vec.y = float(sin(route.fpStartAngle));
        }
    }
    break;
    }
    return bRv;
}
//////////////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////////////


//////////////////////////////////////////////////////////////////////////////////////
// CAIFullRoute implementation
//////////////////////////////////////////////////////////////////////////////////////
// return true if position changed
void CAIFullRoute::RelocateStart(const CPlot3D& point)
{
    start.x=Meter2AITile(point.x);start.y=Meter2AITile(point.y);
}
bool CAIFullRoute::SetStartPos(const CPlot3D &pos, const CPlot3D &look, int _nStartSegment)
{
    bool bRv;
    float fpAngle, fpStartX, fpStartY;
    float fpDirX, fpDirY, fpDx, fpDy;
    fpDirX = look.x;
    fpDirY = look.y;
    double fpM = sqrt(sqr(fpDirX) + sqr(fpDirY));
    if (fpM > 0)
    {
        fpDx = float(fpDirX / fpM);
        fpDy = float(fpDirY / fpM);
        fpAngle = float(atan2(fpDy, fpDx));
    }
    else
    {
        fpDx = 0;
        fpDy = 0;
        fpAngle = 0;
    }
    fpStartX = Meter2AITile(pos.x);
    fpStartY = Meter2AITile(pos.y);

    bRv = moveType == Stand && fpStartAngle == fpAngle && start.x == fpStartX &&
          start.y == fpStartY;
    moveType = Stand;
    start.x = fpStartX;
    start.y = fpStartY;
    fpStartAngle = fpAngle;
    nStartSegment = _nStartSegment;
    route.Clear();
    return !bRv;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::MakeRotation(const CPlot3D &dstVec, float fpAngSpeed)
{
    moveType = Rotate;
    rotate.fpFinalAngle = (float)atan2(dstVec.y, dstVec.x);
    rotate.fpAngleSpeed = fpAngSpeed;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::MakeAttackMotion(int _nTargetID, int _nHitSegment, int _nTurnFinish)
{
    moveType = Attack;
    attack.nTargetID = _nTargetID;
    attack.nHitSegment = _nHitSegment;
    attack.nTurnFinishSegment = _nTurnFinish;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::MakeAttackPointMotion(const CPlot3D &dstVec, int _nHitSegment, int _nTurnFinish)
{
    moveType = AttackPoint;
    attack1.fpFinalAngle = (float)atan2(dstVec.y, dstVec.x);
    attack1.nHitSegment = _nHitSegment;
    attack1.nTurnFinishSegment = _nTurnFinish;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::MakeMovement(float _fpFinishX, float _fpFinishY)
{
    moveType = Walk;
    walk.fpFinishX = _fpFinishX;
    walk.fpFinishY = _fpFinishY;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::DoNotTurnToAttack(int nWhomID)
{
    if (moveType != Attack)
        return;
    if (attack.nTargetID == nWhomID)
        attack.nTargetID = -1;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::Freeze(int nStep)
{
    nStartSegment += nStep;
    if (moveType == Attack)
    {
        attack.nHitSegment += nStep;
        attack.nTurnFinishSegment += nStep;
    }
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::SetSpeed(WORD wSpeed256)
{
    for (POSITION pos = route.route.GetHeadPosition(); pos;)
        route.route.GetNext(pos).wSpeed256 = wSpeed256;
}
//////////////////////////////////////////////////////////////////////////////////////
CPlot3D CAIFullRoute::GetFinalPoint()
{
    if (moveType != Walk)
        return CPlot3D(AITile2Meter(start.x), AITile2Meter(start.y), 0);
    return CPlot3D(AITile2Meter(walk.fpFinishX), AITile2Meter(walk.fpFinishY), 0);
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::Clear()
{
    moveType = Stand;
    start = CPlot2D(0, 0);
    memset(&attack, 0, sizeof(attack));
    fpStartAngle = 0;
    nStartSegment = 0;
    route.Clear();
}
//////////////////////////////////////////////////////////////////////////////////////
struct SUpdateRouteUnit
{
    WORD wXDir : 2;
    WORD wYDir : 2;
    WORD wFlags : 2;
    WORD wSpeed : 10;
};
inline void FormUpdateUnit(SUpdateRouteUnit &res, SRouteUnit &u, short &nPrevX, short &nPrevY)
{
    res.wFlags = u.wFlags;
    res.wSpeed = Min((WORD)1023, u.wSpeed256);
    switch (u.nX - nPrevX)
    {
    case -1:
        res.wXDir = 0;
        break;
    case 0:
        res.wXDir = 1;
        break;
    case 1:
        res.wXDir = 2;
        break;
    default:
        res.wXDir = 3;
        break;
    }
    switch (u.nY - nPrevY)
    {
    case -1:
        res.wYDir = 0;
        break;
    case 0:
        res.wYDir = 1;
        break;
    case 1:
        res.wYDir = 2;
        break;
    default:
        res.wYDir = 3;
        break;
    }
    nPrevX = u.nX;
    nPrevY = u.nY;
}
//////////////////////////////////////////////////////////////////////////////////////
inline void WriteUpdateUnit(CUpdateHistory &pkt, SUpdateRouteUnit &res, SRouteUnit &u)
{
    pkt.WriteDirect(&res, 2);
    if (res.wXDir == 3)
        pkt.WriteDirect(&u.nX, 2);
    if (res.wYDir == 3)
        pkt.WriteDirect(&u.nY, 2);
}
//////////////////////////////////////////////////////////////////////////////////////
inline void ReadUpdateUnit(CUpdateHistory &pkt, SRouteUnit &u, short &nPrevX, short &nPrevY)
{
    SUpdateRouteUnit res;
    pkt.ReadDirect(&res, 2);
    u.wFlags = res.wFlags;
    u.wSpeed256 = res.wSpeed;
    switch (res.wXDir)
    {
    case 0:
        u.nX = nPrevX - 1;
        break;
    case 1:
        u.nX = nPrevX;
        break;
    case 2:
        u.nX = nPrevX + 1;
        break;
    case 3:
        pkt.ReadDirect(&u.nX, 2);
        break;
    }
    switch (res.wYDir)
    {
    case 0:
        u.nY = nPrevY - 1;
        break;
    case 1:
        u.nY = nPrevY;
        break;
    case 2:
        u.nY = nPrevY + 1;
        break;
    case 3:
        pkt.ReadDirect(&u.nY, 2);
        break;
    }
    nPrevX = u.nX;
    nPrevY = u.nY;
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::UpdateTo(CUpdateHistory &pkt)
{
    pkt << BYTE(moveType);
    pkt << BYTE(route.route.GetCount() >> 8);
    pkt << BYTE(route.route.GetCount() & 255);
    pkt.WritePos(start);
    pkt.WriteFloat(fpStartAngle, -FP_2PI, FP_2PI);
    pkt << nStartSegment;
    pkt << attack.nTargetID;
    pkt << attack.nHitSegment;
    pkt << attack.nTurnFinishSegment;
    //
    SUpdateRouteUnit updateUnit;
    POSITION pos = route.route.GetHeadPosition();
    short nPrevX = 0, nPrevY = 0;
    while (pos)
    {
        SRouteUnit &unit = route.route.GetNext(pos);
        FormUpdateUnit(updateUnit, unit, nPrevX, nPrevY);
        WriteUpdateUnit(pkt, updateUnit, unit);
        pkt.WriteDirect(&unit.point.x,4);pkt.WriteDirect(&unit.point.y,4);pkt.WriteDirect(&unit.supportZ,4);pkt.WriteDirect(&unit.terrain,2);
    }
}
//////////////////////////////////////////////////////////////////////////////////////
void CAIFullRoute::UpdateFrom(CUpdateHistory &pkt)
{
    int nCount;
    BYTE cNum, hPart, lPart;
    pkt >> cNum;
    moveType = EMovement(cNum);
    pkt >> hPart;
    pkt >> lPart;
    nCount = (((int)hPart) << 8) + lPart;
    pkt.ReadPos(start);
    pkt.ReadFloat(fpStartAngle, -FP_2PI, FP_2PI);
    pkt >> nStartSegment;
    pkt >> attack.nTargetID;
    pkt >> attack.nHitSegment;
    pkt >> attack.nTurnFinishSegment;
    route.route.RemoveAll();
    //
    short nPrevX = 0, nPrevY = 0;
    for (int i = 0; i < nCount; i++)
    {
        SRouteUnit &unit = route.route.GetAt(route.route.AddTail(SRouteUnit()));
        ReadUpdateUnit(pkt, unit, nPrevX, nPrevY);
        pkt.ReadDirect(&unit.point.x,4);pkt.ReadDirect(&unit.point.y,4);pkt.ReadDirect(&unit.supportZ,4);pkt.ReadDirect(&unit.terrain,2);
    }
}
//////////////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////////////////
