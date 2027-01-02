#include "StdAfx.h"
static const char LOCAL_FILE[] = __FILE__;
/////////////////////////////////////////////////////////////////////////////////////
#include "SpellDatabase.h"
#include "MagicCatalog.h"
#include "../Combat/NewCombatRules.h"

#include "../Resources/CMappedResource.h"
#include "../Formats/AssetCodec.h"
/////////////////////////////////////////////////////////////////////////////////////
SSpellDatabase theSpellDatabase;
/////////////////////////////////////////////////////////////////////////////////////
BOOL SSpellDatabase::Load(LPCSTR pszPath, LPCSTR pszFName)
{
    CString szPathName = CString(pszPath) + pszFName;
    CMappedResource res;
    if (res.OpenResource(szPathName) == FALSE)
        return ReportError("Can't open database file \"%s\"\n", szPathName.GetString());
    //
    DWORD num;
    LPBYTE pData = res.GetFile("spells.sdb", &num);
    if (!pData)
        return ReportError("Can't open spells database\n");
    //
    CMemorySave file;

    file.StartSaving();
    file.Write(pData, num);
    file.Seek(0);
    file.StartLoading();

    spells.Load(file, 1);
    if (NewCombat::Enabled()) {
        for (int i = 0; i < spells.GetNumEntries(); ++i) {
            auto spell = *spells[i];
            const float bonus = MagicCatalog::Bonus(spell.GetCodeName());
            if (!bonus) continue;
            spell.fpEffect += bonus;
            spells.ReplaceEntry(spell);
        }
    }
    if (NewCombat::Enabled() && spells.GetNumEntries() == TrialCharms::LightStep &&
        spells["strength"] && spells["speed"]) {
        for (const auto& recipe : TrialCharms::Recipes) {
            auto entry = *spells[recipe.source];
            entry.szName = recipe.code;
            entry.szCodeName = recipe.code;
            if (!spells.AddEntry(&entry)) return ReportError("Duplicate trial charm %s", recipe.code);
        }
    }
    runes.Load(file, 2);
    //
    CStructureSaver saver;
    saver.Start(file, true);
    AssetCodec::Archive(saver).AddT(3, cspells);
    AssetCodec::Archive(saver).AddT(4, carmors);
    AssetCodec::Archive(saver).AddT(5, cweapons);
    saver.Finish(file);
    //
    res.CloseFile(pData);
    res.CloseResource();
    //
    return TRUE;
}
/////////////////////////////////////////////////////////////////////////////////////
