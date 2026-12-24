#pragma once

#include <functional>
#include <list>
#include "../Combat/CombatCaptions.h"
/////////////////////////////////////////////////////////////////////////////////////
const int FHP_FLYTIME = 3000;
const DWORD BRIEFING_TO_SAY = 0x80000000;
/////////////////////////////////////////////////////////////////////////////////////
struct SFlyingHPDesc
{
public:
    int nUnitID; // unit which received damage
    int nAmount; // amount of damage received
    DWORD dwDamageFlags;
    DWORD dwTime; // time of receiving
};
/////////////////////////////////////////////////////////////////////////////////////
class CNeedDeleteFlyingHPFunctional
{
    DWORD dwCurrTime;

public:
    explicit CNeedDeleteFlyingHPFunctional(const DWORD dwCurrentTime)
        : dwCurrTime(dwCurrentTime)
    {
    }
    bool operator()(const SFlyingHPDesc &desc) const
    {
        return (int)dwCurrTime - (int)desc.dwTime > FHP_FLYTIME;
    }
};
/////////////////////////////////////////////////////////////////////////////////////
class CNeedDeleteFlyingHPFunctional2
{
public:
    CNeedDeleteFlyingHPFunctional2() {}
    bool operator()(const SFlyingHPDesc &desc) const
    {
        return (desc.dwDamageFlags & BRIEFING_TO_SAY) ? true : false;
    }
};
/////////////////////////////////////////////////////////////////////////////////////
class CRenderer;
class CTexture;
class CFlyingHitPoints
{
private:
    CTexture *pTexture;
    std::list<SFlyingHPDesc> damages;
    CombatCaptions::List captions; // why the damage is what it is, off by default (F10)
    void AddSign(const CombatReport::Strike &strike, DWORD now);
    void PublishCaptions(DWORD now, float width, float height);

public:
    CFlyingHitPoints();
    ~CFlyingHitPoints();

    void SetTexture(CTexture *pTex) { pTexture = pTex; }
    void ReceiveDamage(int nUnitID, int nAmount, DWORD dwDamageFlags = 0);
    BOOL Draw(CRenderer *pRend);
};
