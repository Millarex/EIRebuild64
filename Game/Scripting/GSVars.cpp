#include "StdAfx.h"
#include "../Diagnostics/GameJournal.h"
static const char LOCAL_FILE[] = __FILE__;
/////////////////////////////////////////////////////////////////////////////////////
#include "GSVars.h"
#include "../Modding/ModRuntime.h"
#include "../Modding/ModPackage.h"
#include "../Core/GeneralSettings.h"
#include "../World/ServerConsts.h"

/////////////////////////////////////////////////////////////////////////////////////
// диапазон в котором выдаются значения функцией GetPersonageIDByName
const int N_FIRST_PERS_ID = 1000000000;
const int N_PERS_ID_NUMBER = 1000000000;
/////////////////////////////////////////////////////////////////////////////////////
// CGSVariableSet
/////////////////////////////////////////////////////////////////////////////////////
float CGSVariableSet::GetVar(const char *pszName)
{
    const CModPackage *package = ModRuntime::Current();
    if (package && package->SpellAddon().Feature46() == 1)
    {
        // ASI matches a prefix or four bytes at offset 4, case-sensitive.
        // Read current fields on every call; stored variables stay unchanged.
        if (strncmp(pszName, "Diff", 4) == 0)
            return static_cast<float>(theSettings.nDifficultyLevel);
        if (strlen(pszName) >= 8 && memcmp(pszName + 4, "peed", 4) == 0)
            // Retail fild interprets this DWORD as a signed 32-bit integer.
            return static_cast<float>(static_cast<LONG>(DW_SEGMENT_TIME));
    }
    const_iterator it = find(pszName);
    if (it != end())
        return it->second;
    return 0;
}
/////////////////////////////////////////////////////////////////////////////////////
void CGSVariableSet::SetVar(const char *pszName, float fpVal)
{
    if (pszName[0] == 0)
        return;
    if (fpVal == 0)
        DelVar(pszName);
    else
    {
        const_iterator it = find(pszName);
        GameJournal::Variable(this, pszName, it != end(), it != end() ? it->second : 0, fpVal, false);
        (*this)[pszName] = fpVal;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
// A typed mod session owns addon behavior; ordinary stock launches keep clear().

void CGSVariableSet::DelVar(const char *pszName)
{
    const_iterator it = find(pszName);
    GameJournal::Variable(this, pszName, it != end(), it != end() ? it->second : 0, 0, true);
    erase(pszName);
}
/////////////////////////////////////////////////////////////////////////////////////
void CGSVariableSet::GetVars(const char *pszName, CGSVariableSet &resVars)
{
    int nLeng = static_cast<int>(strlen(pszName));
    resVars.clear();
    for (auto it = begin(); it != end(); ++it)
    {
        if (strncmp(pszName, it->first.c_str(), nLeng) == 0)
            resVars[it->first] = it->second;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CGSVariableSet::Load(CSave &file)
{
    clear();
    for (;;)
    {
        float fpVal;
        CString szName;
        file.Read(szName);
        if (szName == "")
            break;
        file.Read(fpVal);
        (*this)[szName.GetString()] = fpVal;
    }
}
/////////////////////////////////////////////////////////////////////////////////////
void CGSVariableSet::Store(CSave &file)
{
    for (auto it = begin(); it != end(); ++it)
    {
        file.Write(CString(it->first.c_str()));
        file.Write(it->second);
    }
    file.Write(CString(""));
}
/////////////////////////////////////////////////////////////////////////////////////
// personage ID functions
int GetPersonageIDByName(const char *pszGlobalName)
{
    const unsigned char *s = (const unsigned char *)pszGlobalName;
    unsigned long h = 0;
    for (; *s; s++)
        h = 5 * h + toupper(*s);
    return N_FIRST_PERS_ID + (h % N_PERS_ID_NUMBER);
}
/////////////////////////////////////////////////////////////////////////////////////
bool IsIDofPersonage(int nID)
{
    return nID >= N_FIRST_PERS_ID && nID < N_FIRST_PERS_ID + N_PERS_ID_NUMBER;
}
/////////////////////////////////////////////////////////////////////////////////////
