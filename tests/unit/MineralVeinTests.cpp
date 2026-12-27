#include "doctest/doctest.h"
#include "Game/World/MineralVeins.h"

TEST_SUITE_BEGIN("Рудные жилы");

TEST_CASE("Жила находится по карте и номеру камня")
{
    MineralVeins::List list;
    list.Add({"zone1", 1356, "granite", 4});
    list.Add({"zone3obr", 590, "silicon", 3});
    const auto* vein = list.Find("Maps\\Zone1.mob", 1356);
    REQUIRE(vein);
    CHECK(MineralVeins::ItemName(*vein) == "material.granite[4]");
    CHECK(MineralVeins::ItemName(*list.Find("zone3obr.mob", 590)) == "material.silicon[3]");
    // The same number on another map is another stone.
    CHECK_FALSE(list.Find("zone3obr.mob", 1356));
    CHECK_FALSE(list.Find("zone1.mob", 1352));
    CHECK_FALSE(list.Find(nullptr, 1356));
}

TEST_CASE("Ползунок меняет количество, но не опускает его до нуля")
{
    const MineralVeins::Vein vein{"zone1", 1356, "granite", 3};
    CHECK(MineralVeins::ItemName(vein, 200) == "material.granite[6]");
    CHECK(MineralVeins::ItemName(vein, 50) == "material.granite[2]");
    CHECK(MineralVeins::ItemName(vein, 10) == "material.granite[1]");
}

TEST_CASE("Испорченная строка списка не проходит молча")
{
    MineralVeins::List list;
    list.Add({"zone1", 1356, "granite", 4});
    CHECK_THROWS(list.Add({"Zone1.mob", 1356, "silicon", 3}));
    CHECK_THROWS(list.Add({"", 1, "granite", 4}));
    CHECK_THROWS(list.Add({"zone1", 0, "granite", 4}));
    CHECK_THROWS(list.Add({"zone1", 2, "", 4}));
    CHECK_THROWS(list.Add({"zone1", 2, "granite", 0}));
    CHECK(list.All().size() == 1);
}

TEST_CASE("Жилу узнаём по модели")
{
    CHECK(MineralVeins::IsModel("nmomt302"));
    CHECK(MineralVeins::IsModel("NMOMT302"));
    CHECK_FALSE(MineralVeins::IsModel("nmomt301"));
    CHECK_FALSE(MineralVeins::IsModel(nullptr));
}

TEST_SUITE_END();
