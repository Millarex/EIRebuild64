#pragma once

#include "../Formats/Database.h"
#include "../Formats/qdbFormat.h"
/////////////////////////////////////////////////////////////////////////////////////
struct SQuestDatabase
{
public:
    CDatabase<SQDBQuest> quests;
    CDatabase<SQDBBriefing> briefings;

public:
    BOOL Load(LPCSTR pszPath);
    //
    bool AddInfo(BYTE *pData);
    // Добавляет вещь к награде разговора: её покажет итог беседы и получит отряд.
    void AddReward(const std::string &briefing, const std::string &item);
    //
};
/////////////////////////////////////////////////////////////////////////////////////
extern SQuestDatabase theQuestDatabase;