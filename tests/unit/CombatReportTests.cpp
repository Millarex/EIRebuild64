#include "doctest/doctest.h"
#include "Game/Combat/CombatCaptions.h"
#include "Game/UI/CombatTabIcon.h"
#include "external/owned-renderer/Source/combat_caption_layout.h"
#include "external/owned-renderer/Source/combat_icons.h"
#include <cmath>

using namespace CombatReport;

namespace {
Strike Blow(int victim = 20)
{
    Strike strike;
    strike.kind = Kind::Weapon;
    strike.attacker.id = 10;
    strike.attacker.name = u8"Зак";
    strike.attacker.squad = true;
    strike.victim.id = victim;
    strike.victim.name = u8"Волк";
    return strike;
}
Strike Hit(float armor, float blocked, float dealt, int victim = 20)
{
    Strike strike = Blow(victim);
    strike.outcome = Outcome::Hit;
    strike.detailed = true;
    strike.layers = armor;
    strike.blocked = blocked;
    strike.dealt[1] = dealt;
    strike.landed = 0;
    strike.hpBefore = 50;
    strike.hpAfter = 50 - dealt;
    strike.hpMax = 60;
    return strike;
}
bool Contains(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }
}

TEST_SUITE_BEGIN("Подписи и журнал боя");

TEST_CASE("Подпись объясняет, куда делся урон")
{
    CHECK(Describe(Hit(12, 0, 18)).full == u8"30 – броня 12 = 18 в голову");
    CHECK(Describe(Hit(12, 4, 14)).full == u8"30 – броня 12 – блок 4 = 14 в голову");
    CHECK(Describe(Hit(0, 0, 18)).full == u8"18 в голову");
    // 12.4 + 17.4 = 29.8, but the player checks the visible numbers
    CHECK(Describe(Hit(12.4f, 0, 17.4f)).full == u8"29 – броня 12 = 17 в голову");
}

TEST_CASE("Удар без урона называет причину")
{
    Strike strike = Blow();
    strike.roll.known = true;
    strike.roll.score = 47.9f;
    strike.roll.defense = 62;
    CHECK(Describe(strike).full == u8"промах 47 < 62");
    strike.forced = Forced::Miss;
    CHECK(Describe(strike).full == u8"промах (серия)");

    strike = Hit(20, 0, 0);
    CHECK(Stopped(strike) == Outcome::Armor);
    strike.outcome = Stopped(strike);
    CHECK(Describe(strike).full == u8"броня –20");
    strike = Hit(5, 20, 0);
    CHECK(Stopped(strike) == Outcome::Block);
    strike.parry = true;
    CHECK(Stopped(strike) == Outcome::Parry);
}

TEST_CASE("Повторные промахи по одной цели складываются в одну подпись")
{
    CombatCaptions::List list;
    list.Add(Blow(), 1000);
    list.Add(Blow(), 1400);
    list.Add(Blow(), 1800);
    REQUIRE(list.Items().size() == 1);
    CHECK(CombatCaptions::List::Text(list.Items().front(), true) == u8"промах x3");
    list.Add(Blow(30), 1800); // another target
    CHECK(list.Items().size() == 2);
    list.Expire(1800 + CombatCaptions::kLife + 1);
    CHECK(list.Items().empty());
}

TEST_CASE("В толпе число подписей ограничено, чужие бои не подписываются")
{
    CombatCaptions::List list;
    for (int i = 0; i < 10; ++i)
        list.Add(Hit(1, 0, 5), 1000);
    CHECK(list.Items().size() == CombatCaptions::kPerUnit);
    for (int i = 0; i < 100; ++i)
        list.Add(Hit(1, 0, 5, 100 + i), 1000);
    CHECK(list.Items().size() == CombatCaptions::kTotal);

    list.Clear();
    Strike foreign = Hit(1, 0, 5);
    foreign.attacker.squad = false;
    list.Add(foreign, 1000);
    CHECK(list.Items().empty());
}

TEST_CASE("Загрузка сохранения с более ранним временем убирает старые подписи")
{
    CombatCaptions::List list;
    list.Add(Blow(), 50000);
    list.Expire(1000);
    CHECK(list.Items().empty());
}

TEST_CASE("Урон по площади собирается в одну строку журнала")
{
    CombatCaptions::Log log;
    Strike tick = Hit(1, 0, 2);
    tick.area = true;
    for (int i = 0; i < 5; ++i)
        log.Add(tick, 1000 + i * 100);
    CHECK(log.Lines() == 0);
    log.Update(1000 + CombatCaptions::Log::kAreaWindow);
    CHECK(log.Lines() == 1);
    CHECK(Contains(log.Text(), ToCp1251(u8"15 - броня 5 = 10 в голову").c_str()));
    CHECK(Contains(log.Text(), ToCp1251(u8"ударов: 5").c_str()));
}

TEST_CASE("Журнал в игре не растёт бесконечно и остаётся целыми строками")
{
    CombatCaptions::Log log;
    for (int i = 0; i < 1000; ++i)
    {
        log.Add(Blow(), 1000);
        REQUIRE(log.Lines() <= CombatCaptions::Log::kMaximum);
    }
    CHECK(log.Trims() > 0);
    CHECK(log.Text().compare(0, 2, "\aC") == 0);
    CHECK(log.Text().back() == '\n');
    std::size_t lines = 0;
    for (char c : log.Text())
        lines += c == '\n';
    CHECK(lines == log.Lines());
}

TEST_CASE("Строка журнала в игре: кто, кого, сколько и что осталось")
{
    CHECK(LogLine(Hit(12, 0, 18)) == u8"Зак > Волк: 30 - броня 12 = 18 в голову, -18 HP, осталось 32 из 60");
    Strike dead = Hit(0, 0, 50);
    dead.killed = true;
    CHECK(Contains(LogLine(dead), u8"осталось 0 из 60, смерть"));
    CHECK_FALSE(Contains(ToCp1251(LogLine(dead)), "?"));
}

TEST_CASE("Имена переживают перевод в CP1251 и обратно")
{
    const std::string name = u8"Ёж и ёлка, Ящер-2";
    CHECK(FromCp1251(ToCp1251(name).c_str()) == name);
}

TEST_CASE("Подписи не накрывают друг друга и не уходят за экран")
{
    std::vector<owned::CombatCaptionBox> boxes;
    for (int i = 0; i < 24; ++i)
    {
        owned::CombatCaptionBox box;
        box.anchor_x = 400.f + 25.f * (i % 6);
        box.anchor_y = 300.f + 10.f * (i / 6);
        box.width = 90;
        box.height = 14;
        box.age = (i % 5) / 5.f;
        box.order = i;
        boxes.push_back(box);
    }
    owned::combat_caption_layout(boxes, 1280, 720, 1);
    int shown = 0;
    for (std::size_t a = 0; a < boxes.size(); ++a)
    {
        if (!boxes[a].shown)
            continue;
        ++shown;
        CHECK(boxes[a].left >= 0);
        CHECK(boxes[a].top >= 0);
        for (std::size_t b = a + 1; b < boxes.size(); ++b)
        {
            if (!boxes[b].shown)
                continue;
            CAPTURE(a);
            CAPTURE(b);
            CHECK((boxes[a].left + boxes[a].width <= boxes[b].left || boxes[b].left + boxes[b].width <= boxes[a].left ||
                   boxes[a].top + boxes[a].height <= boxes[b].top || boxes[b].top + boxes[b].height <= boxes[a].top));
        }
    }
    CHECK(shown > 6);
    CHECK(boxes.back().shown); // the newest always finds its place first
}

TEST_CASE("Над головой свой значок только там, где у игры его нет")
{
    CHECK(Blow().Overhead() == Sign::Miss);
    CHECK(Hit(12, 0, 18).Overhead() == Sign::None); // the number is enough
    Strike stopped = Hit(20, 0, 0);
    stopped.outcome = Outcome::Armor;
    CHECK(stopped.Overhead() == Sign::Armor);
    stopped.block = 5; // the game draws its shield
    CHECK(stopped.Overhead() == Sign::None);
    stopped.block = 0;
    stopped.parry = true; // and its crossed swords
    CHECK(stopped.Overhead() == Sign::None);
    Strike foreign = Blow();
    foreign.attacker.squad = false;
    CHECK(foreign.Overhead() == Sign::None);
}

TEST_CASE("Значки промаха и брони: белые в чёрной обводке, помещаются в свою клетку")
{
    const auto pixels = owned::combat_icon_pixels();
    const int size = owned::kCombatIconSize, width = size * owned::kCombatIconCount;
    REQUIRE(pixels.size() == std::size_t(width * size * 4));
    for (int icon = 0; icon < owned::kCombatIconCount; ++icon)
    {
        CAPTURE(icon);
        int white = 0, black = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                const auto *pixel = &pixels[(y * width + icon * size + x) * 4];
                white += pixel[3] == 255 && pixel[0] == 255;
                black += pixel[3] == 255 && pixel[0] == 0;
                if (x == 0 || y == 0 || x == size - 1 || y == size - 1)
                    CHECK(pixel[3] == 0); // nothing leaks into the neighbour
            }
        CHECK(white > 250);
        CHECK(black > 150);
    }
}

TEST_CASE("Скрещённые мечи помещаются в кнопку 30x20")
{
    for (float side : {-1.f, 1.f})
    {
        CombatTabIcon::Point points[CombatTabIcon::kSwordPoints];
        CombatTabIcon::Sword(side, points);
        for (const auto &point : points)
        {
            CHECK(std::fabs(point.x) <= 15.f);
            CHECK(std::fabs(point.y) <= 10.f);
        }
        for (unsigned char index : CombatTabIcon::kSwordFaces)
            CHECK(index < CombatTabIcon::kSwordPoints);
    }
}

TEST_SUITE_END();
