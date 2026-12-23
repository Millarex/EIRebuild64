#pragma once

#include "../Formats/Database.h"
#include "../Formats/ldbFormat.h"

struct SLeverDatabase
{
public:
    CDatabase<SLDBPrototype> levers;

public:
    BOOL Load(LPCSTR pszPath);
};

extern SLeverDatabase theLeverDatabase;
