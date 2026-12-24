#include "doctest/doctest.h"
#include "Game/Diagnostics/JournalFiles.h"

using namespace JournalFiles;

namespace {
const std::wstring run = L"journal-20261224-101500-1234";
}

TEST_SUITE_BEGIN("Журналы");

TEST_CASE("Части одного сеанса идут по порядку имён")
{
    CHECK(PartName(run, 1) == run + L".log");
    CHECK(PartName(run, 2) == run + L".part02.log");
    for (unsigned part = 1; part < PartsPerRun; ++part)
        CHECK(PartName(run, part) < PartName(run, part + 1));
}

TEST_CASE("Удалять можно только свои журналы")
{
    for (unsigned part : {1u, 2u, 20u})
        CHECK(Owned(PartName(run, part)));
    for (const wchar_t* name : {L"journal-20261224-101500-1234.txt", L"journal-20261224-101500-.log", L"journal-мои-заметки-о-первом-акте.log",
             L"journal-20261224-101500-1234.part.log", L"journal-20261224-101500-1234.partXX.log", L"journal-20261224-101500-1234.copy.log",
             L"journal-20261224_101500-1234.log", L".log", L""})
        CHECK_FALSE(Owned(name));
}

// 2026-12-24: every start used to keep only the ten newest journals, so the first runs of a playthrough disappeared.
TEST_CASE("Журналы прошлых сеансов остаются, пока помещаются в общий предел")
{
    std::vector<File> files;
    for (unsigned i = 0; i < 60; ++i)
        files.push_back({L"journal-20261224-1015" + std::to_wstring(10 + i % 50) + L"-" + std::to_wstring(1000 + i) + L".log", i, PartBytes});
    CHECK(Expired(files, run).empty());
}

TEST_CASE("Сверх общего предела уходят самые старые, текущий сеанс остаётся целым")
{
    const std::wstring older = L"journal-20261220-101500-77", old = L"journal-20261221-101500-88";
    std::vector<File> files = {
        {PartName(run, 1), 1, 40}, {PartName(run, 2), 5, 40}, {PartName(old, 1), 3, 40}, {PartName(older, 1), 2, 40}, {L"journal-notes.log", 0, 40}};
    CHECK(Expired(files, run, 200).empty());
    CHECK(Expired(files, run, 170) == std::vector<std::wstring>{PartName(older, 1)});
    CHECK(Expired(files, run, 1) == std::vector<std::wstring>{PartName(older, 1), PartName(old, 1)});
}

TEST_CASE("Один сеанс не вытесняет прежние")
{
    CHECK(PartBytes * PartsPerRun * 2 < TotalBytes);
}

TEST_SUITE_END();
