#include "StdAfx.h"
#include "UnitServer.h"
#include "../Diagnostics/CorePerf.h"
#include "../Modding/ModPackage.h"
#include <cmath>
#include <string>
#include "../Math/RandomGen.h"
#include "../AI/aiSettings.h"
#include "ModAnimationLoop.h"
#include "CastRhythm.h"
#include "../Combat/NewCombatRules.h"
// CUnitServer: последовательности SL0AnimationSeq, уровень L0 и выбор анимаций.
/////////////////////////////////////////////////////////////////////////////////////
#ifndef _DEBUG
#pragma optimize("agw", on)
#endif
/////////////////////////////////////////////////////////////////////////////////////
// SUnitCommand

/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
// SL0AnimationSeq
SL0AnimationSeq &SL0AnimationSeq::operator+=(const SL0AnimationSeq &add)
{
    for (int i = 0; i < add.animations.GetSize(); i++)
    {
        auto &a = add.animations[i];
        if (a.bStart != 0xff)
        {
            if (a.bCyclic == 0xff)
                AddSimple(add.GetStartId(i), a.nLength);
            else
                Append(a, add.GetStartId(i), add.GetCycleId(i));
        }
        else if (a.bCyclic == 0xfe && add.GetCycleId(i) == 0xffffffffu)
            AddPumpCycle();
        else
            AddCycle(add.GetCycleId(i));
    }
    return *this;
}
/////////////////////////////////////////////////////////////////////////////////////
EUnitAnimationSpeed SL0AnimationSeq::GetAnimationSpeed()
{
    if (animations.GetSize() == 0)
        return UAS_NORMAL_;
    return animations[0].animationSpeed;
}
/////////////////////////////////////////////////////////////////////////////////////
void SL0AnimationSeq::EnsureIds()
{
    while (startIds.GetSize() < animations.GetSize())
    {
        const int index = static_cast<int>(startIds.GetSize());
        startIds.Add(animations[index].bStart == 0xff ? 0xffffffffu : animations[index].bStart);
        cycleIds.Add(animations[index].bCyclic == 0xff ? 0xffffffffu : animations[index].bCyclic);
    }
}
DWORD SL0AnimationSeq::GetStartId(int index) const
{
    return index < startIds.GetSize() ? startIds[index] : (animations[index].bStart == 0xff ? 0xffffffffu : animations[index].bStart);
}
DWORD SL0AnimationSeq::GetCycleId(int index) const
{
    return index < cycleIds.GetSize() ? cycleIds[index] : (animations[index].bCyclic == 0xff ? 0xffffffffu : animations[index].bCyclic);
}
void SL0AnimationSeq::SetStartId(int index, DWORD id)
{
    EnsureIds();
    startIds[index] = id;
    animations[index].bStart = id == 0xffffffffu ? 0xff :
        (id > 253 ? 0xfe : BYTE(id));
}
void SL0AnimationSeq::SetCycleId(int index, DWORD id)
{
    EnsureIds();
    cycleIds[index] = id;
    animations[index].bCyclic = id == 0xffffffffu ? 0xff :
        (id > 253 ? 0xfe : BYTE(id));
}
void SL0AnimationSeq::Append(const SL0Animation &animation, DWORD startId, DWORD cycleId)
{
    EnsureIds();
    animations.Add(animation);
    startIds.Add(startId);
    cycleIds.Add(cycleId);
}
void SL0AnimationSeq::AddSimple(DWORD bStart, int nLength)
{
    SL0Animation animation;
    animation.nLength = nLength;
    Append(animation, bStart, 0xffffffffu);
    SetStartId(static_cast<int>(animations.GetSize() - 1), bStart);
}
/////////////////////////////////////////////////////////////////////////////////////
void SL0AnimationSeq::AddCycle(DWORD bCycle)
{
    if (animations.GetSize() == 0 ||
        GetCycleId(static_cast<int>(animations.GetSize() - 1)) != 0xffffffffu)
        Append(SL0Animation(), 0xffffffffu, 0xffffffffu);
    SL0Animation &a = animations[animations.GetSize() - 1];
    SetCycleId(static_cast<int>(animations.GetSize() - 1), bCycle);
    a.nLength = -1;
}
/////////////////////////////////////////////////////////////////////////////////////
void SL0AnimationSeq::AddPumpCycle()
{
    AddCycle(0xfe);
    cycleIds[animations.GetSize() - 1] = 0xffffffffu;
}
/////////////////////////////////////////////////////////////////////////////////////
void SL0AnimationSeq::SetSpeed(EUnitAnimationSpeed speed)
{
    for (int i = 0; i < animations.GetSize(); i++)
        animations[i].animationSpeed = speed;
}
/////////////////////////////////////////////////////////////////////////////////////
void SL0AnimationSeq::SetSoundSet(BYTE bSoundSet)
{
    for (int i = 0; i < animations.GetSize(); i++)
        animations[i].bSoundSet = bSoundSet;
}
/////////////////////////////////////////////////////////////////////////////////////
bool SL0AnimationSeq::IsEndless()
{
    for (int i = 0; i < animations.GetSize(); i++)
    {
        if (animations[i].nLength < 0)
            return true;
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
// returns -1 if animation is endless
int SL0AnimationSeq::GetLength()
{
    int nLeng = 0;
    for (int i = 0; i < animations.GetSize(); i++)
    {
        if (animations[i].nLength < 0)
            return -1;
        nLeng += animations[i].nLength;
    }
    return nLeng;
}
/////////////////////////////////////////////////////////////////////////////////////
bool SL0AnimationSeq::IsSame(SL0AnimationSeq &cmp)
{
    if (animations.GetSize() != cmp.animations.GetSize())
        return false;
    for (int i = 0; i < animations.GetSize(); i++)
    {
        if (animations[i] != cmp.animations[i] ||
            GetStartId(i) != cmp.GetStartId(i) || GetCycleId(i) != cmp.GetCycleId(i))
            return false;
    }
    return true;
}
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////////////
// SL0Command
void SL1Command::Clear()
{
    attackAnimation.Clear();
    nTargetID = -1;
    nTimeStrikeMoment = nHitTime = 0;
    eAttackLocation = RPGHL_BODY;
    fpHitDist2 = 1e38f;
    bCast = false;
    bCalledShot = false;
    castType = RPGMST_UNKNOWN;
}
/////////////////////////////////////////////////////////////////////////////////////
void SL1Command::CreateCastAttack(SL0AnimationSeq animation, int nTime, int nHit,
                                  ERPGMagicSubtypes magicType)
{
    Clear();
    nTimeStrikeMoment = nTime;
    nHitTime = nHit + nTime;
    attackAnimation = animation;
    bCast = true;
    castType = magicType;
}
/////////////////////////////////////////////////////////////////////////////////////
void SL1Command::CreateAimlessAttack(SL0AnimationSeq animation, int nTime, int nHit)
{
    Clear();
    nTimeStrikeMoment = nTime;
    nHitTime = nHit + nTime;
    attackAnimation = animation;
    bCast = false;
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! Level 0 of commands execution
/////////////////////////////////////////////////////////////////////////////////////
// здесь проверяется не пришло ли время сменить текущий фрагмент анимации на следующий
bool CUnitServer::L0ShiftAnimations()
{
    UpdateAnimationLoop();
    bool bRv = false;
    CWorldServer *pWS = (CWorldServer *)GetWorld();
    int nTime = pWS->GetSegmentTimeCounter();
    for (;;)
    {
        if (level0Animation.animations.GetSize() == 0)
            return bRv;
        SL0Animation &a = level0Animation.animations[0];
        if (a.nLength == -1)
            return bRv;
        if (a.nLength + level0Animation.nStartSegment > nTime)
            return bRv;
        bRv = true;
        // перейдем к следующей анимации
        bool bShiftStartTime = true;
        if (level0Animation.animations.GetSize() > 1)
        {
            if (level0Animation.animations[1].IsEmpty())
            {
                level0Animation.SetStartId(1, level0Animation.GetStartId(0));
                level0Animation.SetCycleId(1, level0Animation.GetCycleId(0));
                level0Animation.animations[1].nLength += a.nLength;
                if (level0Animation.animations[1].animationSpeed == UAS_FROZEN)
                {
                    int nSomeTime = nTime - level0Animation.nStartSegment - a.nLength;
                    nSomeTime = Min(nSomeTime, a.nLength);
                    if (nSomeTime > 0)
                        level0Animation.nStartSegment += nSomeTime;
                }
                bShiftStartTime = false;
            }
        }
        if (bShiftStartTime)
            level0Animation.nStartSegment += a.nLength;
        level0Animation.animations.RemoveAt(0);
        level0Animation.startIds.RemoveAt(0);
        level0Animation.cycleIds.RemoveAt(0);
    }
    return bRv;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L0StartNextAnimationSegment()
{
    if (level0Animation.animations.GetSize() != 0)
    {
        SL0Animation &a = level0Animation.animations[0];
        if (!a.IsEmpty())
        {
            if (a.bCyclic == 0xfe && level0Animation.GetCycleId(0) == 0xffffffffu)
                lpUnit->LowStartAnimation(a.bStart, a.bCyclic,
                    level0Animation.nStartSegment, a.bSoundSet);
            else
                lpUnit->LowStartAnimationExtended(level0Animation.GetStartId(0),
                    level0Animation.GetCycleId(0), level0Animation.nStartSegment, a.bSoundSet);
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L0StartAnimation(SL0AnimationSeq &anim)
{
    level0Animation = anim;
    level0Animation = anim; // CRAP - compiler generates wrong code without this line
    if (level0Animation.nStartSegment == -1)
        level0Animation.nStartSegment = GetWorldBase()->GetSegmentTimeCounter();

    L0ShiftAnimations();
    L0StartNextAnimationSegment();
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L0GetAnimation(SL0AnimationSeq &curAnimation)
{
    curAnimation = level0Animation;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L0Freeze(bool bFreeze)
{
    bL0Frozen = bFreeze;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L0FreezeMovement(bool bFreeze)
{
    bL0MovementFrozen = bFreeze;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::L0HasAnimation()
{
    return !level0Animation.IsEmpty();
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::L0IsPlayingSuffer()
{
    if (level0Animation.animations.GetSize() > 0)
    {
        const DWORD startId = level0Animation.GetStartId(0);
        if (startId == 0xffffffffu) return false;
        const SADEntry *pEntry = lpUnit->GetAnimationByIndex(startId);
        if (pEntry && (pEntry->dwFlags & ADB_ACTIONS) == ADB_ACTION_SUFFER)
        {
            if (level0Animation.nStartSegment + pEntry->dwAnimationLength >
                static_cast<DWORD>(GetWorldBase()->GetSegmentTimeCounter()))
                return true;
        }
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::L0Segment()
{
    CorePerf::Scope coreTiming(CorePerf::L0);
    if (bL0Frozen)
    {
        lpUnit->LowLocomotionSpeed(ULS_FROZEN);
        lpUnit->LowAnimationSpeed(UAS_FROZEN);
        path.curSegment.Freeze(1);
        level0Animation.Freeze(1);
        sufferAnimationMem.Freeze(1);
        level1Command.Freeze(1);
        lpUnit->nAnimationStartSegment++;
        return;
    }
    if (bL0MovementFrozen)
    {
        path.curSegment.Freeze(1);
        sufferAnimationMem.Freeze(1);
        level1Command.Freeze(1);
        lpUnit->LowLocomotionSpeed(ULS_FROZEN);
    }
    else
        lpUnit->LowLocomotionSpeed(ULS_NORMAL);

    if (L0ShiftAnimations())
        L0StartNextAnimationSegment();

    EUnitAnimationSpeed animSpeed = level0Animation.GetAnimationSpeed();
    if (animSpeed == UAS_FROZEN)
    {
        level0Animation.Freeze(1);
        if (level0Animation.animations.GetSize())
            level0Animation.animations[0].nLength--;
        else
            ASSERT(0);
    }
    lpUnit->LowAnimationSpeed(animSpeed);
}
/////////////////////////////////////////////////////////////////////////////////////
// !!! Different animations handling code
/////////////////////////////////////////////////////////////////////////////////////
// works for UC_ATTACK only
bool CUnitServer::CalcAttackDirection(SL1Command &cmd, SL0AnimationSeq &res, int &nHit,
                                      CMapObject *pMO)
{
    CorePerf::AiTimer timing(CorePerf::AiAttackDirection);
    DWORD dwAttackFlags;
    if (pMO->WhoAmI() != HPC_UNIT) // this is non-unit map object
    {
        cmd.eAttackLocation = RPGHL_BODY;
        dwAttackFlags = ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_MIDDLE;
    }
    else // unit
    {
        SUnitBasicCmd atkCmd;
        atkCmd.MakeAttack(pMO);
        CUnit *pVictim = static_cast<CUnit *>(pMO);
        CPlot3D ptWe = lpUnit->GetCP();
        CPlot3D ptVictim = pVictim->GetTargetCP();
        float fVictimDistance = fabs(ptWe - ptVictim);
        float fAttackDistance = Min(GetHitDist(atkCmd), fVictimDistance);

        const SRPGUnitStats &rpgVictimUnitStats =
            static_cast<CUnitServer *>(pVictim->GetUnitSpecific())->rpgUnitStats;
        float fAttackerZ = ptWe.z + lpUnit->CalcZ(ptWe.x, ptWe.y);
        float fAttackerHeight = lpUnit->GetUnitHeight();
        float fVictimZ = ptVictim.z + pVictim->CalcZ(ptVictim.x, ptVictim.y);
        float fVictimHeight = pVictim->GetUnitHeight();
        ERPGHitLocations hl;
        ERPGHitLocations targetHL = (ERPGHitLocations)curCommand.nQSpellNum;
        DWORD dir = ADB_MODIFIER_VDIRECTION1_MIDDLE;
        // выбираем HitLocation, куда будет нанесён удар
        // по новым веяниям (24.05.2000) он (HL) не должен зависеть от взаимного расположения юнитов
        if (targetHL == RPGHL_ALL) // если targetHL не определён, то выбираем рандомно
        {
            ERPGHitLocations hls[20] = { RPGHL_HEAD,  RPGHL_HEAD,  RPGHL_BODY,  RPGHL_BODY,
                                         RPGHL_BODY,  RPGHL_BODY,  RPGHL_BODY,  RPGHL_BODY,
                                         RPGHL_LHAND, RPGHL_LHAND, RPGHL_LHAND, RPGHL_RHAND,
                                         RPGHL_RHAND, RPGHL_RHAND, RPGHL_LLEG,  RPGHL_LLEG,
                                         RPGHL_LLEG,  RPGHL_RLEG,  RPGHL_RLEG,  RPGHL_RLEG };
            ERPGHitLocations addonHls[20] = { RPGHL_HEAD,  RPGHL_HEAD,  RPGHL_BODY,  RPGHL_BODY,
                                         RPGHL_BODY,  RPGHL_BODY,  RPGHL_BODY,  RPGHL_BODY,
                                         RPGHL_BODY,  RPGHL_LHAND, RPGHL_LHAND, RPGHL_RHAND,
                                         RPGHL_RHAND, RPGHL_LLEG,  RPGHL_LLEG,  RPGHL_LLEG,
                                         RPGHL_LLEG,  RPGHL_RLEG,  RPGHL_RLEG,  RPGHL_RLEG };
            const auto *hitMod = ModRuntime::Current();
            const ERPGHitLocations *locations = hitMod && hitMod->CombatSetting("JMVAttacks") ? addonHls : hls;
            DWORD dwProbability = random.Get(0, 19);
            hl = rpgVictimUnitStats.GetNearestHitLocation(locations[dwProbability]);
        }
        else if ((targetHL >= 0) &&
                 (targetHL <
                  RPGHL_ALL)) // если targetHL определён, то берём его (с validation check)
            hl = targetHL;
        else // в случае непоняток бьём в тело
            hl = rpgVictimUnitStats.GetNearestHitLocation(RPGHL_BODY);
        // после того, как мы выбрали HL, выбираем направление анимации удара, исходя из hl
        float fTgValue = 0;
        if (fAttackerZ + fAttackerHeight < fVictimZ)
        {
            dir = ADB_MODIFIER_VDIRECTION1_UP;
            // tangent value to correct attack direction
            fTgValue = (fVictimZ - (fAttackerZ + fAttackerHeight)) / fAttackDistance;
        }
        else if (fVictimZ + fVictimHeight < fAttackerZ)
        {
            dir = ADB_MODIFIER_VDIRECTION1_DOWN;
            // tangent value to correct attack direction
            fTgValue = (fAttackerZ - (fVictimZ + fVictimHeight)) / fAttackDistance;
        }
        else
        {
            // выбираем высоту удара, исходя из пересечения отрезков
            float fMax = Min(fAttackerZ + fAttackerHeight, fVictimZ + fVictimHeight);
            float fMin = Max(fAttackerZ, fVictimZ);
            float fValue = fMin;
            float fMin2 = fMin, fMax2 = fMax;
            switch (hl)
            {
            case RPGHL_LLEG:
            case RPGHL_RLEG:
                fMin2 = Max(fMin, fVictimZ);
                fMax2 = Min(fMax, fVictimZ + fVictimHeight * 0.4f);
                break;
            case RPGHL_LHAND:
            case RPGHL_RHAND:
            case RPGHL_BODY:
                fMin2 = Max(fMin, fVictimZ + fVictimHeight * 0.4f);
                fMax2 = Min(fMax, fVictimZ + fVictimHeight * 0.8f);
                break;
            case RPGHL_HEAD:
                fMin2 = Max(fMin, fVictimZ + fVictimHeight * 0.8f);
                fMax2 = Min(fMax, fVictimZ + fVictimHeight);
                break;
            default:
                ASSERT(0); // этого не должно случаться
            }
            if (MINT((fMax2 - fMin2) * 100.0f) > 0)
                fValue = fMin2 + random.Get(MINT((fMax2 - fMin2) * 100.0f) - 1) * 0.01f;
            else if (MINT((fMax - fMin) * 100.0f) > 0)
                fValue = fMin + random.Get(MINT((fMax - fMin) * 100.0f) - 1) * 0.01f;
            // attacker range (vertical attack direction modifier)
            if (IsValInRange<bool>(fValue, fAttackerZ,
                                   fAttackerZ + fAttackerHeight * 0.4f)) // range 0 - 0.4
                dir = ADB_MODIFIER_VDIRECTION1_DOWN;
            else if (IsValInRange<bool>(fValue, fAttackerZ + fAttackerHeight * 0.4f,
                                        fAttackerZ + fAttackerHeight * 0.8f)) // range 0.4 - 0.8
                dir = ADB_MODIFIER_VDIRECTION1_MIDDLE;
            else if (IsValInRange<bool>(fValue, fAttackerZ + fAttackerHeight * 0.8f,
                                        fAttackerZ + fAttackerHeight)) // range 0.8 - 1
                dir = ADB_MODIFIER_VDIRECTION1_UP;
            // tangent value to correct attack direction
            fTgValue = fabs(fValue - fAttackerZ + fAttackerHeight * 0.7f) / fAttackDistance;
        }
        // angle correction for ranged attack (attack distance > 5)
        if (fAttackDistance > 5)
        {
            if (fTgValue > 1.73205f)
                dir = ADB_MODIFIER_VDIRECTION1_UP;
            else if (fTgValue < -1.73205f)
                dir = ADB_MODIFIER_VDIRECTION1_DOWN;
            else
                dir = ADB_MODIFIER_VDIRECTION1_MIDDLE;
        }
        // выбираем горизонтальное направление удара
        dir |= ADB_MODIFIER_HDIRECTION1_MIDDLE;
        // 'long' and 'short' attacks for non-humans
        if (lpUnit->GetTypeID() != MOTID_HUMAN)
        {
            float fCheckHitDistance = GetCloseAttackDist(atkCmd);
            if (fVictimDistance < fCheckHitDistance - 0.15f)
                dir = ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_DOWN;
            else
                dir = ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_MIDDLE;
        }

        cmd.eAttackLocation = hl;
        dwAttackFlags = dir;
    }
    // assert for correct Hit Location
    ASSERT(cmd.eAttackLocation < RPGHL_UNKNOWN);
    //
    GetAttackAnimation(res, nHit, UC_ATTACK, dwAttackFlags);

    return true;
}
/////////////////////////////////////////////////////////////////////////////////////
// Animation flags related functions
DWORD CUnitServer::GetAnimationWeaponMask()
{
    CItemWeapon *pWeapon = lpUnit->GetCurrentQWeapon();
    if (pWeapon)
        return (1 << pWeapon->GetWeaponType());
    else if (rpgUnitStats.rpgNAWWeaponType < RPGWST_UNKNOWN)
        return (1 << rpgUnitStats.rpgNAWWeaponType);

    return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
// only humans have attack/neutral (i.e. aggressive) states
DWORD CUnitServer::GetPoseAnimationMask(const SL1Pose &pose)
{
    switch (pose.pose)
    {
    case UP_LAY:
        return ADB_STATE_LIE;
    case UP_CRAWL:
        return ADB_STATE_WARRY;
    case UP_STAND:
        if (pose.bAggressive || (lpUnit->GetTypeID() != MOTID_HUMAN))
            return ADB_STATE_ATTACK;
        else
            return ADB_STATE_NEUTRAL;
    case UP_REST:
        return ADB_STATE_REST;
    }
    ASSERT(0);
    return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
// uc_attack/uc_skill
void CUnitServer::GetAttackAnimation(SL0AnimationSeq &res, int &nHit, EUnitCommand cmd,
                                     DWORD dwAttackFlags)
{
    bool bAddPoseChange = false;
    EUnitPose actionPose = UP_CRAWL;
    const SADEntry *pEntry;
    DWORD dwAnimationFlags, dwWeaponFlags = 0;
    res.Clear();
    if (cmd == UC_SKILL)
    {
        switch (dwAttackFlags)
        {
        case RPGMSKL_TAME:
            dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 19;
            bAddPoseChange = currentPose.pose != UP_CRAWL;
            break;
        case RPGMSKL_STEALING:
            dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 20;
            bAddPoseChange = currentPose.pose != UP_CRAWL;
            break;
        case RPGMSKL_SCIENCE:
            dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 21;
            bAddPoseChange = currentPose.pose != UP_CRAWL;
            break;
        case RPGMSKL_LOOT:
            if (currentPose.pose == UP_STAND)
            {
                if (IsCurrentWeaponABow())
                    dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 52;
                else
                    dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 48;
                bAddPoseChange = false;
            }
            else
            {
                if (IsCurrentWeaponABow())
                    dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 22;
                else
                    dwAnimationFlags = ADB_MODIFIER_SPECIAL_1 * 53;
                bAddPoseChange = currentPose.pose != UP_CRAWL;
            }
            if (GetAnimationWeaponMask() == 0)
                dwAnimationFlags |= ADB_WEAPON_BOW;
            else
                dwAnimationFlags |= GetAnimationWeaponMask();
            break;
        }
        dwAnimationFlags |= ADB_ACTION_SPECIAL | ADB_STAGE_UNIQUE | ADB_STATE_NEUTRAL;
    }
    else
    {
        dwWeaponFlags = GetAnimationWeaponMask();
        dwAnimationFlags = dwAttackFlags | dwWeaponFlags | ADB_ACTION_ATTACK | ADB_STAGE_UNIQUE |
                           ADB_STATE_ATTACK;
    }
    const DWORD requestedFlags = dwAnimationFlags;
    const bool directedAttack = cmd == UC_ATTACK &&
        (dwAttackFlags & ADB_MODIFIERS) !=
            (ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_MIDDLE);
    // The strict attack lookup is only a probe: the ordinary/weapon-independent
    // lookup below still runs on failure. Report a gap only after that lookup.
    pEntry = lpUnit->GetAnimation(dwAnimationFlags, false, cmd != UC_ATTACK);
    const bool missingDirection = directedAttack && !pEntry;
    if ((pEntry == 0 || (pEntry->dwFlags & dwWeaponFlags) != dwWeaponFlags) && cmd == UC_ATTACK)
    {
        dwAttackFlags = ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_MIDDLE;
        dwAnimationFlags = dwAttackFlags | dwWeaponFlags | ADB_ACTION_ATTACK | ADB_STAGE_UNIQUE |
                           ADB_STATE_ATTACK;
        pEntry = lpUnit->GetAnimation(dwAnimationFlags);
        if (missingDirection)
            GameJournal::MissingAnimation(lpUnit->GetMaskName(), requestedFlags,
                pEntry ? GameJournal::AnimationGapResult::Ordinary : GameJournal::AnimationGapResult::Missing);
        if (pEntry == 0)
        {
            OutputDebugString(
                "Fucking ShITTT!!! ArtIsTs MuSt diE!!! CaN'T FiNd pRoPER ANiMatioN!!!\n");
            //			dwAttackFlags = 0;
            //			dwAnimationFlags = GetAnimationWeaponMask() | ADB_ACTION_ATTACK |
            // ADB_STAGE_CYCLE | ADB_STATE_ATTACK;
            pEntry = lpUnit->GetAnimationByIndex(0); // GetAnimation( dwAnimationFlags );
        }
    }
    if(cmd==UC_ATTACK)if(auto*mod=ModRuntime::Current()){
        std::string name=mod->DualAnimation(*lpUnit);
        if(!name.empty())if(const SADEntry*dual=lpUnit->GetAnimationEntry(name.c_str()))
            if(!mod->DualStrikes(name.c_str(),GetAnimationLength(dual->dwEntryIndex)).empty())pEntry=dual;
    }
    ASSERT(pEntry);
    nHit = 0;
    if (pEntry)
    {
        if (bAddPoseChange)
        {
            SL0AnimationSeq t;
            SL1Pose srcPose, dstPose;
            dstPose.Convert(actionPose);
            srcPose = currentPose;
            if (GetTransAnimation(t, srcPose, dstPose))
            {
                res.Append(t.animations[0], t.GetStartId(0), t.GetCycleId(0));
                nHit += t.animations[0].nLength;
            }
        }
        res.AddSimple(pEntry->dwEntryIndex, GetAnimationLength(pEntry->dwEntryIndex));
        nHit += GetAnimationHit(pEntry->dwEntryIndex);
        if (bAddPoseChange)
        {
            SL0AnimationSeq t;
            SL1Pose srcPose, dstPose;
            srcPose.Convert(actionPose);
            dstPose = currentPose;
            if (GetTransAnimation(t, srcPose, dstPose))
                res.Append(t.animations[0], t.GetStartId(0), t.GetCycleId(0));
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// uc_castpoint, uc_castunit, length in segments
void CUnitServer::GetCastAnimation(SL0AnimationSeq &res, int &nHit, EUnitCommand cmd, int nLength, float fpSpeed)
{
    const SADEntry *pEntry;
    DWORD dwAnimationFlags;
    res.Clear();
    if (lpUnit->GetTypeID() == MOTID_HUMAN)
    {
        dwAnimationFlags = GetAnimationWeaponMask() | ADB_ACTION_CAST | ADB_STAGE_UNIQUE;
        if (currentPose.pose == UP_CRAWL)
            dwAnimationFlags |= ADB_STATE_WARRY | ADB_MODIFIER_HDIRECTION1_MIDDLE |
                                ADB_MODIFIER_VDIRECTION1_MIDDLE;
        else
        {
            if (currentPose.bAggressive)
                dwAnimationFlags |= ADB_STATE_ATTACK;
            else
                dwAnimationFlags |= ADB_STATE_NEUTRAL;
            if (random.Get(0, 1) == 0)
                dwAnimationFlags |= ADB_MODIFIER_HDIRECTION1_MIDDLE |
                                    ADB_MODIFIER_VDIRECTION1_MIDDLE;
            else
                dwAnimationFlags |= ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_UP;
        }
    }
    else
    {
        dwAnimationFlags = ADB_ACTION_ATTACK | ADB_STAGE_UNIQUE | ADB_STATE_ATTACK;
        dwAnimationFlags |= ADB_MODIFIER_HDIRECTION1_MIDDLE | ADB_MODIFIER_VDIRECTION1_MIDDLE;
    }
    pEntry = lpUnit->GetAnimation(dwAnimationFlags);
    ASSERT(pEntry);
    nHit = 0;
    if (pEntry)
    {
        if (auto *mod = ModRuntime::Current(); mod && mod->CombatSetting("AttackAnimSpeed") &&
            !mod->CombatSetting("JMVAttacks"))
            lpUnit->fpAnimationCoeff = float(pEntry->dwAnimationLength) / float(nLength);

        // Люди: подготовка длинная, после выпуска руки опускаются быстро. Общее время то же.
        const int motion = GetAnimationLength(pEntry->dwEntryIndex);
        if (lpUnit->GetTypeID() == MOTID_HUMAN && NewCombat::Enabled())
        {
            const auto plan = CastRhythm::Make(nLength, motion, GetAnimationHit(pEntry->dwEntryIndex), fpSpeed);
            nHit = plan.Release();
            if (!plan.hold)
            {
                res.AddSimple(pEntry->dwEntryIndex, nHit + plan.ending);
                return;
            }
            res.AddSimple(pEntry->dwEntryIndex, plan.raise);
            res.AddSimple(0xffffffffu, plan.hold);
            res.AddSimple(0xffffffffu, plan.ending);
            res.SetSpeed(UAS_NORMAL_);
            res.animations[1].animationSpeed = UAS_FROZEN;
            return;
        }
        if (nLength > GetAnimationLength(pEntry->dwEntryIndex))
        {
            // if this is a levitating unit then it should continue previous animation (rotate)
            // until its possible to play cast animation
            if ((rpgUnitStats.dwLocomotion == 2 || rpgUnitStats.dwLocomotion == 3))
            {
                nHit = GetAnimationHit(pEntry->dwEntryIndex);
                int nPause = nLength - GetAnimationLength(pEntry->dwEntryIndex);
                res.AddSimple(0xffffffffu, nPause);
                res.AddSimple(pEntry->dwEntryIndex, GetAnimationLength(pEntry->dwEntryIndex));
                nHit += nPause;
            }
            else
            {
                // make animation with freezing at the middle
                nHit = GetAnimationHit(pEntry->dwEntryIndex);
                int nPause = nLength - GetAnimationLength(pEntry->dwEntryIndex);
                res.AddSimple(pEntry->dwEntryIndex, nHit);
                res.AddSimple(0xffffffffu, nPause);
                res.AddSimple(0xffffffffu, GetAnimationLength(pEntry->dwEntryIndex) - nHit);
                res.SetSpeed(UAS_NORMAL_);
                res.animations[1].animationSpeed = UAS_FROZEN;
                nHit += nPause;
            }
        }
        else
        {
            res.AddSimple(pEntry->dwEntryIndex, GetAnimationLength(pEntry->dwEntryIndex));
            nHit = GetAnimationHit(pEntry->dwEntryIndex);
        }
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// юнит получил по репе или другому месту и должен изобразить что ему хреново
void CUnitServer::GetSufferAnimation(SL0AnimationSeq &res, int nSufferDirection, bool bDiyng,
                                     bool bMoving)
{
    const SADEntry *pEntry;
    DWORD dwAnimationFlags;

    res.Clear();
    dwAnimationFlags = GetAnimationWeaponMask();
    dwAnimationFlags |= GetPoseAnimationMask(currentPose);
    if (lpUnit->GetTypeID() == MOTID_HUMAN)
    {
        if (bDiyng) // suffer direction are valid only for humans
        {
            if (currentPose.pose == UP_REST)
                dwAnimationFlags |= ADB_MODIFIER_DIRECTION2_MM;
            else if ((currentPose.pose == UP_LAY) || (currentPose.pose == UP_CRAWL))
            {
                if (currentPose.pose == UP_CRAWL && bMoving)
                {
                    dwAnimationFlags &= ~ADB_MODIFIERS;
                    dwAnimationFlags |= random.Get(0, 1) == 0 ? ADB_MODIFIER_DIRECTION2_FM
                                                              : ADB_MODIFIER_DIRECTION2_BM;
                }
                else
                    dwAnimationFlags |= ADB_MODIFIER_DIRECTION2_MM;
            }
            else
            {
                dwAnimationFlags |= nSufferDirection;
                // if moving only forward/backward directions
                if (bMoving)
                {
                    // TODO: похоже здесь потерялись скобки, вернул на место
                    if (((dwAnimationFlags & ADB_MODIFIERS) != ADB_MODIFIER_DIRECTION2_FM) ||
                        ((dwAnimationFlags & ADB_MODIFIERS) != ADB_MODIFIER_DIRECTION2_BM))
                    {
                        dwAnimationFlags &= ~ADB_MODIFIERS;
                        dwAnimationFlags |= random.Get(0, 1) == 0 ? ADB_MODIFIER_DIRECTION2_FM
                                                                  : ADB_MODIFIER_DIRECTION2_BM;
                    }
                }
            }
        }
        else // suffer
            dwAnimationFlags |= ADB_MODIFIER_DIRECTION2_MM;
        dwAnimationFlags &= ~(ADB_STATE_ATTACK | ADB_STATE_NEUTRAL);
        if (bMoving && (currentPose.pose != UP_LAY))
        {
            if (currentPose.bRun && currentPose.pose == UP_STAND)
                dwAnimationFlags |= ADB_MODIFIER_ACTION_RUN | ADB_STATE_ATTACK;
            else
                dwAnimationFlags |= ADB_MODIFIER_ACTION_WALK | ADB_STATE_NEUTRAL;
        }
        else if (currentPose.pose == UP_LAY)
            dwAnimationFlags |= ADB_MODIFIER_ACTION_STAY | ADB_STATE_LIE;
        else
            dwAnimationFlags |= ADB_MODIFIER_ACTION_STAY | ADB_STATE_NEUTRAL;
    }
    else
    {
        if (bMoving && !bDiyng)
            return;
        if ((nSufferDirection == ADB_MODIFIER_DIRECTION2_ML) ||
            (nSufferDirection == ADB_MODIFIER_DIRECTION2_MR))
            dwAnimationFlags |= ADB_MODIFIER_DIRECTION2_MM | ADB_MODIFIER_ACTION_STAY;
        else
            dwAnimationFlags |= nSufferDirection | ADB_MODIFIER_ACTION_STAY;
    }

    if (bDiyng)
        dwAnimationFlags |= ADB_ACTION_DEATH | ADB_STAGE_UNIQUE;
    else
        dwAnimationFlags |= ADB_ACTION_SUFFER | ADB_STAGE_UNIQUE;
    const DWORD requestedFlags = dwAnimationFlags;
    const bool directedDeath = bDiyng && (dwAnimationFlags & ADB_MODIFIER_DIRECTION2_MASK) != 0;
    pEntry = lpUnit->GetAnimation(dwAnimationFlags, true, !directedDeath);

    // try to find 'MM' animation for dying
    if (bDiyng && (pEntry == 0))
    {
        dwAnimationFlags &= ~ADB_MODIFIER_DIRECTION2_MASK;
        dwAnimationFlags |= ADB_MODIFIER_DIRECTION2_MM;
        pEntry = lpUnit->GetAnimation(dwAnimationFlags);
        if (directedDeath)
            GameJournal::MissingAnimation(lpUnit->GetMaskName(), requestedFlags,
                pEntry ? GameJournal::AnimationGapResult::Ordinary : GameJournal::AnimationGapResult::Missing);
    }

    // TODO: Эта проверка в текущей версии довольно часто фейлится, что приводит к раздражающе
    // частым вылетам. После ее выключения визуально ничего неестественного в анимациях не произошло
    // ASSERT(pEntry);

    // в положении лёжа нет анимаций ранения
    if (!bDiyng && (currentPose.pose == UP_LAY))
        pEntry = 0;
    //
    if (pEntry)
        res.AddSimple(pEntry->dwEntryIndex, GetAnimationLength(pEntry->dwEntryIndex));
    if (bMoving)
        res.SetSpeed(UAS_MOVEMENT);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::SelectStandingIdle(SL0AnimationSeq &sequence)
{
    if (!lpUnit || currentPose.pose != UP_STAND || currentPose.bAggressive ||
        sequence.animations.GetSize() != 1)
        return;

    const SL0Animation &stock = sequence.animations[0];
    if (stock.bStart != 0xff || stock.bCyclic != 0xfe)
        return;
    const DWORD cycle = sequence.GetCycleId(0);
    if (cycle > 253 && cycle != 0xffffffffu)
        return;

    const DWORD flags = GetAnimationWeaponMask() | ADB_STATE_NEUTRAL |
        ADB_ACTION_IDLE | ADB_STAGE_CYCLE | ADB_MODIFIER_IDLE_STAY;
    if (!lpUnit->GetAnimationEntryByIndex(254) || !lpUnit->pADFileHdr)
        return;

    const SADEntry *entry = nullptr;
    unsigned eligible = 0;
    const unsigned threshold = random.Get(0, 99);
    for (DWORD index = 254; index < lpUnit->pADFileHdr->dwCount; ++index)
    {
        const SADEntry *candidate = lpUnit->GetAnimationByIndex(index);
        if (!candidate || candidate->dwEntryIndex != index ||
            candidate->dwProbability < threshold || !candidate->Match(flags) ||
            !lpUnit->CanPlayAnimation(candidate))
            continue;
        // This particular ADB entry lacks its referenced ANM clip.
        if (index == 256 && strcmp(candidate->pszAnimationName, "2hscidle22") == 0)
            continue;
        ++eligible;
        if (!entry || random.Get(0, eligible - 1) == 0)
            entry = candidate;
    }
    if (!entry || entry->dwEntryIndex <= 253)
        return;

    sequence.Clear();
    sequence.AddCycle(entry->dwEntryIndex);
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GetIdleAnimation(SL0AnimationSeq &res)
{
    const SADEntry *pEntry;
    res.Clear();
    if (currentPose.pose == UP_STAND && currentPose.bAggressive == false)
    {
        res.AddPumpCycle();
        SelectStandingIdle(res);
        return;
    }
    DWORD dwAnimationFlags = GetAnimationWeaponMask();
    dwAnimationFlags |= GetPoseAnimationMask(currentPose);
    dwAnimationFlags |= ADB_ACTION_IDLE | ADB_STAGE_CYCLE | ADB_MODIFIER_IDLE_STAY;
    pEntry = lpUnit->GetAnimation(dwAnimationFlags);
    if (pEntry)
        res.AddCycle(pEntry->dwEntryIndex);
}
/////////////////////////////////////////////////////////////////////////////////////
SL0AnimationSeq *CUnitServer::GetIdleAnimation()
{
    DWORD dwAnimationFlags = GetAnimationWeaponMask();
    dwAnimationFlags |= GetPoseAnimationMask(currentPose);
    if (animIdleCache.dwAnimationFlags != dwAnimationFlags)
    {
        animIdleCache.dwAnimationFlags = dwAnimationFlags;
        GetIdleAnimation(animIdleCache.anim);
    }
    else
    {
        animIdleCache.anim.nStartSegment = -1;
        // Native GetIdleCached inlines the miss path: one selection per call.
        SelectStandingIdle(animIdleCache.anim);
    }
    return &animIdleCache.anim;
}
/////////////////////////////////////////////////////////////////////////////////////
void CUnitServer::GetMoveAnimation(SL0AnimationSeq &res, bool bStart)
{
    const SADEntry *pEntry;
    res.Clear();
    DWORD dwAnimationFlags = GetAnimationWeaponMask(), dwPose;
    dwPose = GetPoseAnimationMask(currentPose);
    if (dwPose == ADB_STATE_NEUTRAL && !bStart && lpUnit->GetTypeID() == MOTID_HUMAN)
        dwPose = ADB_STATE_ATTACK;
    dwAnimationFlags |= dwPose;
    if (lpUnit->IsRunning())
        dwAnimationFlags |= ADB_ACTION_RUN;
    else
        dwAnimationFlags |= ADB_ACTION_WALK;
    if (bStart)
        dwAnimationFlags |= ADB_STAGE_START;
    else
    {
        dwAnimationFlags |= ADB_STAGE_CYCLE;
        if (lpUnit->GetTypeID() == MOTID_HUMAN && !lpUnit->IsRunning()) // хромого бега в игре нет
        {
            if (rpgUnitStats.GetMoveDamageModifier() <= theAIGeneralSettings.fDamageLevel2Value)
                dwAnimationFlags |= ADB_MODIFIER_WALK_LAME2;
            else if (rpgUnitStats.GetMoveDamageModifier() <=
                     theAIGeneralSettings.fDamageLevel1Value)
                dwAnimationFlags |= ADB_MODIFIER_WALK_LAME1;
        }
    }
    pEntry = lpUnit->GetAnimation(dwAnimationFlags);
    if (pEntry)
    {
        if (bStart)
            res.AddSimple(pEntry->dwEntryIndex, GetAnimationLength(pEntry->dwEntryIndex));
        else
            res.AddCycle(pEntry->dwEntryIndex);
    }
    res.SetSpeed(UAS_MOVEMENT);
}
/////////////////////////////////////////////////////////////////////////////////////
SL0AnimationSeq *CUnitServer::GetMoveAnimation()
{
    DWORD dwAnimationFlags = GetAnimationWeaponMask();
    dwAnimationFlags |= GetPoseAnimationMask(currentPose);
    if (lpUnit->IsRunning())
        dwAnimationFlags |= ADB_ACTION_RUN;
    else
    {
        dwAnimationFlags |= ADB_ACTION_WALK;
        if (lpUnit->GetTypeID() == MOTID_HUMAN)
        {
            if (rpgUnitStats.GetMoveDamageModifier() <= theAIGeneralSettings.fDamageLevel2Value)
                dwAnimationFlags |= ADB_MODIFIER_WALK_LAME2;
            else if (rpgUnitStats.GetMoveDamageModifier() <=
                     theAIGeneralSettings.fDamageLevel1Value)
                dwAnimationFlags |= ADB_MODIFIER_WALK_LAME1;
        }
    }
    if (animMoveCache.dwAnimationFlags != dwAnimationFlags)
    {
        animMoveCache.dwAnimationFlags = dwAnimationFlags;
        SL0AnimationSeq &move = animMoveCache.anim;
        if (lpUnit->GetTypeID() == MOTID_HUMAN)
        {
            // we are using startmove + cyclemove for humans
            SL0AnimationSeq moveCyc;
            GetMoveAnimation(moveCyc);
            GetMoveAnimation(move, true);
            move += moveCyc;
        }
        else
            GetMoveAnimation(move);
    }
    return &animMoveCache.anim;
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::IsMoveAnimation(SL0AnimationSeq &res)
{
    return animMoveCache.anim.IsSame(res);
}
/////////////////////////////////////////////////////////////////////////////////////
bool CUnitServer::GetTransAnimation(SL0AnimationSeq &res, const SL1Pose &srcPose,
                                    const SL1Pose &dstPose)
{
    const SADEntry *pEntry;
    res.Clear();
    if ((lpUnit->GetTypeID() != MOTID_HUMAN) && (dstPose.pose != UP_REST) &&
        (srcPose.pose != UP_REST))
        return false;
    if (srcPose.pose == dstPose.pose &&
        (srcPose.pose != UP_STAND || srcPose.bAggressive == dstPose.bAggressive))
        return false;
    DWORD dwAnimationFlags = GetAnimationWeaponMask();
    dwAnimationFlags |= GetPoseAnimationMask(srcPose);
    dwAnimationFlags |= ADB_ACTION_CROSS;
    switch (dstPose.pose)
    {
    case UP_STAND:
        if (dstPose.bAggressive || (lpUnit->GetTypeID() != MOTID_HUMAN))
            dwAnimationFlags |= ADB_MODIFIER_CROSS_TO_ATTACK;
        else
            dwAnimationFlags |= ADB_MODIFIER_CROSS_TO_NEUTRAL;
        break;
    case UP_CRAWL:
        dwAnimationFlags |= ADB_MODIFIER_CROSS_TO_WARRY;
        break;
    case UP_LAY:
        dwAnimationFlags |= ADB_MODIFIER_CROSS_TO_LIE;
        break;
    case UP_REST:
        dwAnimationFlags |= ADB_MODIFIER_CROSS_TO_REST;
        break;
    }
    if ((srcPose.pose == UP_REST || dstPose.pose == UP_REST) && !lpUnit->HasRestAnimations())
    {
        GameJournal::MissingAnimation(lpUnit->GetMaskName(), dwAnimationFlags,
            GameJournal::AnimationGapResult::SkipTransition);
        return false;
    }
    pEntry = lpUnit->GetAnimation(dwAnimationFlags);
    if (pEntry)
    {
        res.AddSimple(pEntry->dwEntryIndex, GetAnimationLength(pEntry->dwEntryIndex));
        return true;
    }
    return false;
}
/////////////////////////////////////////////////////////////////////////////////////
int CUnitServer::CalcSufferDirection(CUnit *pAttacker, BOOL bAreaSpell)
{
    int nSufferDirection;
    CPlot3D ptDamageFrom;
    float fpForward, fpRight;
    // определим direction в котором колбаснет геро
    nSufferDirection = 0;
    nSufferDirection = ADB_MODIFIER_DIRECTION2_MM;
    if (pAttacker)
    {
        if (bAreaSpell)
            nSufferDirection = ADB_MODIFIER_DIRECTION2_MM;
        else
        {
            ptDamageFrom = pAttacker->GetCP() - lpUnit->GetCP();
            fpForward = -(ptDamageFrom * lpUnit->GetYAxis());
            fpRight = -(ptDamageFrom * lpUnit->GetXAxis());
            if (fabs(fpForward) > fabs(fpRight))
            {
                if (fpForward > 0)
                    nSufferDirection = ADB_MODIFIER_DIRECTION2_BM;
                else
                    nSufferDirection = ADB_MODIFIER_DIRECTION2_FM;
            }
            else
            {
                if (fpRight > 0)
                    nSufferDirection = ADB_MODIFIER_DIRECTION2_ML;
                else
                    nSufferDirection = ADB_MODIFIER_DIRECTION2_MR;
            }
        }
    }
    return nSufferDirection;
}
/////////////////////////////////////////////////////////////////////////////////////
int CUnitServer::GetAnimationLength(DWORD bAnim)
{
    const SADEntry *pEntry = lpUnit->GetAnimationByIndex(bAnim);
    if (pEntry)
        return static_cast<int>(pEntry->dwAnimationLength / lpUnit->GetAnimationCoeff(pEntry));
    return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
int CUnitServer::GetAnimationHit(DWORD bAnim)
{
    const SADEntry *pEntry = lpUnit->GetAnimationByIndex(bAnim);
    if (pEntry)
        return static_cast<int>(pEntry->dwHit / lpUnit->GetAnimationCoeff(pEntry));
    return 0;
}

void CUnitServer::QueueAnimationLoop(DWORD id)
{
    nextCommand.Clear();
    nextCommand.dwParam=id;
    nextCommand.cmd=UC_PLAYANIMCYCLE;
}

void CUnitServer::StopAnimationLoop()
{
    CGSVariableSet* vars;std::string key;DWORD id;
    if(!ModAnimationLoop::Read(this,vars,key,id))return;
    vars->DelVar(key.c_str());
    const bool pending=ModAnimationLoop::Matches(nextCommand,id);
    const bool current=ModAnimationLoop::Matches(curCommand,id)||
        (pending&&curCommand.cmd==UC_PLAYANIMCYCLE);
    if(current&&eL1State==UL1_SPECIAL_CYCLE)L1SetPhase(UL1_NONE);
    if(pending)nextCommand.Clear();
    if(current&&nextCommand.cmd==UC_NONE){
        nextCommand.Clear();nextCommand.cmd=UC_IDLE;nextCommand.bDoItFast=true;
    }
}

void CUnitServer::UpdateAnimationLoop()
{
    CGSVariableSet* vars;std::string key;DWORD id;
    if(!ModAnimationLoop::Read(this,vars,key,id))return;
    if(lpUnit->IsDead()||lpUnit->IsInvalid()){vars->DelVar(key.c_str());return;}
    const bool pending=ModAnimationLoop::Matches(nextCommand,id);
    const bool current=ModAnimationLoop::Matches(curCommand,id);
    if((!ModAnimationLoop::Housekeeping(nextCommand.cmd)&&!pending)||
        (!pending&&!current&&!ModAnimationLoop::Housekeeping(curCommand.cmd))){
        StopAnimationLoop();return;
    }
    if(pending){
        if(eL1State==UL1_SPECIAL_CYCLE&&curCommand.cmd==UC_PLAYANIMCYCLE)L1SetPhase(UL1_NONE);
        return;
    }
    if(current&&eL1State==UL1_SPECIAL_CYCLE){
        if(nextCommand.cmd!=UC_NONE)nextCommand.Clear();
        return;
    }
    QueueAnimationLoop(id);
}
/////////////////////////////////////////////////////////////////////////////////////
SL0AnimationSeq *CUnitServer::GetExtendedAnimationSequence(unsigned kind)
{
    switch (kind)
    {
    case 1: return &level0Animation;
    case 2: return &level1Command.attackAnimation;
    case 3: return &sufferAnimationMem;
    case 4: return &animMoveCache.anim;
    case 5: return &animIdleCache.anim;
    default: return nullptr;
    }
}
