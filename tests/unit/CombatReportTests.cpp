#include "doctest/doctest.h"
#include "Game/Combat/CombatCaptions.h"
#include "Game/Combat/CombatRolls.h"
#include "Game/UI/CombatTabIcon.h"
#include "Game/UI/RefusalSign.h"
#include "external/owned-renderer/Source/combat_caption_layout.h"
#include "external/owned-renderer/Source/combat_icons.h"
#include "external/owned-renderer/Source/combat_text.h"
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
    CHECK(Contains(log.Text(), "15 - \aI1""5 \aI; = "));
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

TEST_CASE("Строка журнала: удар, урон, защита, часть тела, итог")
{
    CHECK(LogLine(Hit(12, 0, 18)) == u8"Зак " + std::string(kIconBlade) + u8" Волк: " + kTypeSigns[0] + "30 - \aI1""12 \aI; = -18 HP (32/60)");
    auto riposte = Hit(12, 0, 18);
    riposte.talents = u8"зуб за зуб";
    CHECK(Contains(LogLine(riposte), u8"(32/60), зуб за зуб"));
    CHECK(Contains(LogLine(Hit(12, 4, 14)), "30 - \aI4""4 - \aI1""12 \aI; = -14 HP (36/60)"));
    CHECK(Contains(LogLine(Hit(0, 0, 18)), "18 \aI; = -18 HP (32/60)"));
    // Округление забирает первое число: видимая арифметика сходится.
    CHECK(Contains(LogLine(Hit(12.4f, 0, 17.4f)), "29 - \aI1""12 \aI; ="));
    Strike head = Hit(4, 0, 26);
    head.health = 1.3f;
    CHECK(Contains(LogLine(head), "30 - \aI1""4 \aI;x1.3 = "));
    Strike leg = Hit(0, 0, 18);
    leg.landed = 5;
    leg.newlyLost = 1u << 5;
    CHECK(Contains(LogLine(leg), "18 \aI@ = -18 HP"));
    CHECK(Contains(LogLine(leg), u8", нога травмирована"));
    leg.landed = kAllParts;
    CHECK(Contains(LogLine(leg), "18 \aIA = -18 HP"));
    CHECK_FALSE(Contains(ToCp1251(LogLine(leg)), "?"));
}

TEST_CASE("Строка журнала: чем бьют, видно по значку")
{
    Strike strike = Hit(0, 0, 18);
    strike.tool = Tool::Blade;
    strike.left = true;
    CHECK(std::string(ToolIcon(strike)) == kIconLeftBlade);
    strike.tool = Tool::Arrow;
    CHECK(std::string(ToolIcon(strike)) == kIconArrow);
    strike.tool = Tool::Spell;
    CHECK(std::string(ToolIcon(strike)) == kIconSpell);
    strike.tool = Tool::Unknown;
    strike.kind = Kind::Magic;
    CHECK(std::string(ToolIcon(strike)) == kIconSpell);
}

TEST_CASE("Строка журнала: змея кусает двумя видами урона")
{
    Strike bite = Hit(5, 0, 25);
    bite.modern = true;
    bite.warded = 2;
    bite.incoming[0] = 20;
    bite.incoming[4] = 10;
    CHECK(Contains(LogLine(bite), (std::string(kTypeSigns[0]) + "20 + " + kTypeSigns[4] + "10 - \aI1""3 - " + kWardSign + "2 \aI; = -25 HP").c_str()));
    CHECK_FALSE(Contains(ToCp1251(LogLine(bite)), "?"));
}

TEST_CASE("Строка журнала: внезапная атака критом зачарованным кинжалом")
{
    CombatCaptions::Log log;
    Strike stab = Hit(4, 0, 30);
    stab.critical = 1;
    stab.backstab = 2;
    Strike fire = Hit(0, 0, 12);
    fire.kind = Kind::Magic;
    fire.enchant = true;
    fire.landed = kAllParts;
    fire.dealt[1] = 0;
    fire.dealt[3] = fire.incoming[3] = 12;
    fire.killed = true;
    CHECK(Contains(LogLine(stab), (std::string(1, kGold) + kIconBack + kIconCritical + kTypeSigns[0] + "34" + kPlain + " - \aI1""4").c_str()));
    CHECK(LogLine(fire, true) == std::string(kIconIndent) + ' ' + kIconSpell + ' ' + kTypeSigns[3] + u8"12 \aIA = смерть");
    log.Add(stab, 1000);
    log.Add(fire, 1010);
    CHECK(log.Lines() == 2);
    CHECK(Contains(log.Text(), "\aC\xFF\xD6\x54")); // крит золотой
    const std::string second = log.Text().substr(log.Text().find('\n') + 1);
    CHECK_FALSE(Contains(second, ToCp1251(u8"Зак").c_str())); // под своим ударом имена не нужны
    log.Add(Hit(1, 0, 2, 30), 1020);
    log.Add(fire, 1030); // стрела долетела позже чужой строки
    CHECK(Contains(log.Text().substr(log.Text().rfind('\n', log.Text().size() - 2)), ToCp1251(u8"Зак").c_str()));
}

TEST_CASE("Строка журнала: чтение, срыв, смена оружия и брони")
{
    Strike line = Blow();
    line.kind = Kind::Other;
    line.outcome = Outcome::Effect;
    line.tool = Tool::Spell;
    line.friendly = true;
    line.note = ReadingNote(u8"Огненная стрела");
    CHECK(LogLine(line) == u8"Зак \aI8 Волк: читает: Огненная стрела");
    line.victim = line.attacker;
    line.friendly = false;
    line.note = BrokenNote(u8"Огненная стрела");
    CHECK(LogLine(line) == u8"\aI8 Зак: чтение прервано: Огненная стрела");
    CombatCaptions::Log log;
    log.Add(line, 1000);
    CHECK(log.Text().compare(0, 5, "\aC\xFF\x84\x68") == 0); // срыв виден красным

    const Outfit before{u8"Железный меч", {u8"Кожаный шлем", u8"Кольчуга", u8"Перчатка", u8"Перчатка"}};
    CHECK(WeaponNote(before, before).empty());
    CHECK(ArmorNote(before, before).empty());
    const Outfit archer{u8"Охотничий лук", {u8"Кольчуга", u8"Перчатка", u8"Железный шлем"}};
    CHECK(WeaponNote(before, archer) == u8"в руках: Охотничий лук, до этого: Железный меч");
    CHECK(ArmorNote(before, archer) == u8"надето: Железный шлем; снято: Кожаный шлем, Перчатка");
    const Outfit bare;
    CHECK(WeaponNote(before, bare) == u8"в руках: ничего, до этого: Железный меч");
    CHECK(ArmorNote({"", {u8"Кольчуга"}}, bare) == u8"снято: Кольчуга");
    line.tool = Tool::Armor;
    line.note = ArmorNote(bare, archer);
    CHECK(LogLine(line) == u8"\aI1 Зак: надето: Кольчуга, Перчатка, Железный шлем");
    CHECK_FALSE(Contains(ToCp1251(LogLine(line)), "?"));
}

TEST_CASE("Карточка юнита: урон, крит и броня")
{
    NewCombat::Settings rules;
    NewCombat::Strike blow;
    blow.damage.low = 20;
    blow.damage.high = 30;
    blow.critChance = 15;
    CHECK(DamageLine(blow) == std::string(u8"Урон: ") + kTypeSigns[0] + u8"20–30");
    const float power = NewCombat::DamageMultiplier(rules, blow, true, false);
    CHECK(power > 1);
    CHECK(CriticalLine(rules, blow) == u8"Крит 15%: " + Range(20 * power, 30 * power));
    blow.share[0] = .5f;
    blow.share[4] = .5f; // змея
    CHECK(DamageLine(blow) == std::string(u8"Урон: ") + kTypeSigns[0] + u8"10–15 + " + kTypeSigns[4] + u8"10–15");
    const float armor[7] = {4, 5, 6, 1, 2, 3, 0};
    CHECK(ArmorLine(armor, 0) == std::string(u8"Броня: ") + kTypeSigns[0] + "4|" + kTypeSigns[1] + "5|" + kTypeSigns[2] + "6");
    CHECK(ArmorLine(armor, 3) == std::string(u8"Броня: ") + kTypeSigns[3] + "1|" + kTypeSigns[4] + "2|" + kTypeSigns[5] + "3");
}

TEST_CASE("Строка журнала: заклинание без урона и лечение")
{
    Strike slow = Blow();
    slow.kind = Kind::Magic;
    slow.outcome = Outcome::Effect;
    slow.note = HarmNote(u8"замедление", 12.2f);
    CHECK(LogLine(slow) == u8"Зак \aI8 Волк: замедление 12 сек");
    Strike heal = slow;
    heal.victim = heal.attacker;
    heal.friendly = true;
    heal.note = HealNote(20, 51.2f, 60);
    CHECK(LogLine(heal) == u8"\aI8 Зак: лечение +20 HP (52/60)");
    CombatCaptions::Log log;
    log.Add(heal, 1000);
    CHECK(log.Text().compare(0, 5, "\aC\x9A\xDC\x82") == 0); // помощь отряду зелёная
    CombatCaptions::List list;
    list.Add(heal, 1000);
    CHECK(list.Items().empty()); // над головами такого нет
}

TEST_CASE("Удар без урона в журнале объясняется той же арифметикой со значком")
{
    Strike miss = Blow();
    miss.roll.known = miss.roll.modern = true;
    miss.roll.accuracy = 75;
    miss.roll.dodge = 12;
    miss.roll.place = -20;
    miss.roll.chance = 43;
    miss.roll.score = 80.6f;
    miss.aimed = 0;
    CHECK(LogLine(miss) == u8"Зак \aI5 Волк: \aI0 шанс 43%"); // бросок игроку не показываем
    CHECK(Describe(miss).full == u8"промах, шанс 43%");
    const auto quote = [](const char* text) { return std::string(text); };
    CHECK(Contains(JournalLine(miss, quote), "model=new accuracy=75 bonus=0 dodge=12 place=-20 chance=43"));
    CHECK(Contains(JournalLine(Hit(1, 0, 2), quote), "model=old"));

    Strike stopped = Hit(20, 0, 0);
    stopped.modern = true;
    stopped.armorValue = 90;
    stopped.outcome = Stopped(stopped);
    CHECK(Describe(stopped).full == u8"поглощено –20");
    CHECK(Contains(LogLine(stopped), "20 - \aI1""20 = 0"));
    CHECK(Contains(JournalLine(stopped, quote), "armor=90"));
    stopped = Hit(0, 20, 0);
    stopped.outcome = Stopped(stopped);
    CHECK(Contains(LogLine(stopped), "20 - \aI4""20 = 0"));
    stopped.parry = true;
    stopped.outcome = Stopped(stopped);
    CHECK(Contains(LogLine(stopped), "20 - \aI3""20 = 0"));
    stopped = Hit(0, 0, 0);
    stopped.outcome = Stopped(stopped);
    CHECK(Contains(LogLine(stopped), u8": \aI1 без урона"));
}

TEST_CASE("Скользящий удар назван в журнале и записан в файл")
{
    Strike slid = Hit(8, 0, 6);
    slid.modern = slid.glance = true;
    CHECK(Contains(LogLine(slid), u8", скользящий"));
    CHECK(Contains(Describe(slid).full, u8", скользящий"));
    const auto quote = [](const char* text) { return std::string(text); };
    CHECK(Contains(JournalLine(slid, quote), "glance=1"));
    slid.glance = false;
    CHECK_FALSE(Contains(LogLine(slid), u8"скользящий"));
}

TEST_CASE("Прогноз у курсора: шанс и урон, без лишнего")
{
    CHECK(ForecastText(49.6f, 15.2f, 19.8f) == u8"50% 15–20");
    CHECK(ForecastText(100, 0, 0) == "100% 0");
    CHECK(ForecastText(30, 0, .4f) == u8"30% 0–0.4");
    CHECK(ForecastText(30, 7.1f, 6.9f) == "30% 7");
}

TEST_CASE("Убийство скриптом не печатает астрономический урон")
{
    Strike strike = Hit(0, 0, 3.4e36f);
    strike.attacker = {};
    strike.kind = Kind::Other;
    strike.killed = true;
    CHECK(LogLine(strike) == u8"Волк: урон не от удара, смерть");
}

TEST_CASE("Вторая стрела двойного выстрела показывает бросок первой")
{
    CombatRolls::List rolls;
    Roll roll;
    roll.known = true;
    roll.attack = 27;
    rolls.Add(1, 2, 100, roll);
    REQUIRE(rolls.Take(1, 2, 110, 3, 13.693f, true));
    // Fire of the same archer in between has no roll and must not borrow one.
    CHECK_FALSE(rolls.Take(1, 2, 115, kAllParts, 17, false));
    const auto *second = rolls.Take(1, 2, 122, 3, 13.693f, true);
    REQUIRE(second);
    CHECK(second->attack == 27);
    CHECK_FALSE(rolls.Take(1, 2, 122, 3, 9, true));      // another blow
    CHECK_FALSE(rolls.Take(1, 5, 122, 3, 13.693f, true)); // another target
    CHECK_FALSE(rolls.Take(1, 2, 200, 3, 13.693f, true)); // too late

    roll.attack = 40;
    rolls.Add(1, 2, 125, roll);
    CHECK(rolls.Take(1, 2, 126, 3, 13.693f, true)->attack == 40); // its own roll comes first
    for (unsigned i = 0; i < 1000; ++i)
        rolls.Add(1, 2, 126, roll);
    CHECK(rolls.Size() <= CombatRolls::List::kMaximum);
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

TEST_CASE("Скользящий удар во вкладке: значок промаха перед уроном")
{
    Strike strike = Hit(12, 0, 18);
    CHECK(Formula(strike).find(kIconMiss) == std::string::npos);
    strike.glance = true;
    CHECK(Formula(strike).find(kIconMiss) == 0);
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

TEST_CASE("Надпись «внезапная атака» над головой рисуется своей картинкой, а не строкой «со спины» из атласа мода")
{
    owned::CombatTextEntry entry;
    entry.anchor_x = 400;
    entry.anchor_y = 300;
    entry.amount = 27;
    entry.flags = owned::kCombatTextBackstab | owned::kCombatTextCritical;
    for (bool addon : {false, true})
        for (float scale : {1.f, 2.5f})
        {
            CAPTURE(scale);
            std::vector<owned::GameParticleGpu> glyphs, labels;
            REQUIRE(addon ? owned::combat_text_layout_addon(entry, 1024, 768, scale, glyphs, &labels)
                          : owned::combat_text_layout(entry, 1024, 768, scale, glyphs, &labels));
            CHECK(glyphs.size() == 3); // two digits and the critical label
            REQUIRE(labels.size() == 1);
            const float *label = labels[0].center_radius, *critical = glyphs[2].center_radius;
            CHECK(label[2] == doctest::Approx(64 * scale));
            CHECK(label[3] == doctest::Approx(20 * scale));
            CHECK(label[0] == doctest::Approx(critical[0]));
            CHECK(label[1] + label[3] == doctest::Approx(critical[1])); // the next label stands right below
            CHECK(label[1] == doctest::Approx(glyphs[0].center_radius[1] + glyphs[0].center_radius[3]));
        }
}

TEST_CASE("Скользящий удар: значок промаха слева от цифры, у самого промаха цифры нет")
{
    owned::CombatTextEntry entry;
    entry.anchor_x = 400;
    entry.anchor_y = 300;
    entry.amount = 7;
    entry.flags = owned::kAddonTextGlance;
    for (float scale : {1.f, 2.5f})
    {
        CAPTURE(scale);
        std::vector<owned::GameParticleGpu> glyphs, labels, signs, missed;
        REQUIRE(owned::combat_text_layout_addon(entry, 1024, 768, scale, glyphs, &labels, &signs));
        CHECK(glyphs.size() == 1);
        REQUIRE(signs.size() == 1);
        CHECK(signs[0].center_radius[0] + signs[0].center_radius[2] <= glyphs[0].center_radius[0] + 2.5f * scale);
        CHECK(signs[0].center_radius[1] == doctest::Approx(glyphs[0].center_radius[1]));
        CHECK(signs[0].center_radius[3] == doctest::Approx(23 * scale));
        auto miss = entry;
        miss.amount = 0;
        miss.flags = owned::kAddonTextMiss;
        REQUIRE(owned::combat_text_layout_sign(miss, 1024, 768, scale, missed));
        CHECK(missed[0].uv[0] == signs[0].uv[0]); // та же картинка
        CHECK(missed[0].uv[2] == signs[0].uv[2]);
    }
}

TEST_CASE("Картинка «внезапная атака»: две строки, белые буквы в чёрной обводке, края пустые")
{
    const auto pixels = owned::combat_label_pixels();
    const int width = owned::kCombatLabelWidth, height = owned::kCombatLabelHeight, row = height / owned::kCombatLabelRows;
    REQUIRE(pixels.size() == std::size_t(width * height * 4));
    for (int line = 0; line < owned::kCombatLabelRows; ++line)
    {
        CAPTURE(line);
        int white = 0, black = 0;
        for (int y = line * row; y < (line + 1) * row; ++y)
            for (int x = 0; x < width; ++x)
            {
                const auto *pixel = &pixels[(y * width + x) * 4];
                white += pixel[3] == 255 && pixel[0] > 200;
                black += pixel[3] > 200 && pixel[0] < 50;
                if (x == 0 || x == width - 1 || y == 0 || y == height - 1)
                    CHECK(pixel[3] < 64);
            }
        CHECK(white > 250);
        CHECK(black > 250);
    }
}

TEST_CASE("Значки в строке журнала читаются в мелком размере и различаются")
{
    CHECK(std::string(kIconMiss) == "\aI" + std::to_string(int(owned::CombatIcon::miss)));
    CHECK(std::string(kIconArmor) == "\aI" + std::to_string(int(owned::CombatIcon::armor)));
    CHECK(std::string(kIconCritical) == "\aI" + std::to_string(int(owned::CombatIcon::critical)));
    CHECK(std::string(kIconParry) == "\aI" + std::to_string(int(owned::CombatIcon::parry)));
    CHECK(std::string(kIconBlock) == "\aI" + std::to_string(int(owned::CombatIcon::block)));
    CHECK(std::string(kIconBlade) == std::string("\aI") + char('0' + int(owned::CombatIcon::blade)));
    CHECK(std::string(kIconArrow) == std::string("\aI") + char('0' + int(owned::CombatIcon::arrow)));
    CHECK(std::string(kIconSpell) == std::string("\aI") + char('0' + int(owned::CombatIcon::spell)));
    CHECK(std::string(kIconBack) == std::string("\aI") + char('0' + int(owned::CombatIcon::back)));
    CHECK(std::string(kIconIndent) == std::string("\aI") + char('0' + int(owned::CombatIcon::indent)));
    CHECK(kFirstPartIcon == char('0' + int(owned::CombatIcon::man_head)));
    CHECK(kFirstPartIcon + kAllParts == '0' + int(owned::CombatIcon::man_whole));
    for (int size : {12, 16, 22, 40})
        for (int icon = 0; icon < owned::kCombatLineIconCount; ++icon)
        {
            CAPTURE(size);
            CAPTURE(icon);
            const auto shape = owned::combat_line_icon(owned::CombatIcon(icon), size);
            REQUIRE(shape.size() == std::size_t(size * size));
            int bright = 0, dark = 0;
            for (auto value : shape)
            {
                bright += value > 200;
                dark += value > 0 && value < 80;
            }
            if (owned::CombatIcon(icon) == owned::CombatIcon::indent)
            {
                CHECK(bright + dark == 0); // пустое место
                continue;
            }
            CHECK(bright * 25 > size * size);
            CHECK(dark * 25 > size * size);
            for (int other = 0; other < icon; ++other)
                CHECK((shape != owned::combat_line_icon(owned::CombatIcon(other), size) ||
                       owned::combat_line_icon_wound(owned::CombatIcon(icon), size) != owned::combat_line_icon_wound(owned::CombatIcon(other), size)));
        }
}

TEST_CASE("Человечек: красная часть та, куда попал удар")
{
    const auto count = [](owned::CombatIcon icon) {
        int red = 0;
        for (auto mark : owned::combat_line_icon_wound(icon, 22))
            red += mark != 0;
        return red;
    };
    CHECK(count(owned::CombatIcon::blade) == 0);
    const int whole = count(owned::CombatIcon::man_whole);
    for (int part = 0; part < kAllParts; ++part)
    {
        CAPTURE(part);
        const int red = count(owned::CombatIcon(int(owned::CombatIcon::man_head) + part));
        CHECK(red > 5);
        CHECK(red < whole);
    }
}

TEST_CASE("Значок отказа стоит над остриём и не двигает его")
{
    // Две фазы курсора 32x32: первая красная, вторая зелёная.
    std::vector<std::uint32_t> strip(64 * 32);
    for (int i = 0; i < 64 * 32; ++i)
        strip[i] = i % 64 < 32 ? 0xff0000u : 0x00ff00u;
    for (int hot : {0, 16, 31})
        for (auto kind : {RefusalSign::Kind::LowPassage, RefusalSign::Kind::NoWay})
        {
            CAPTURE(hot);
            const auto picture = RefusalSign::Compose(strip, 64, 32, 32, 1, hot, 0, kind);
            REQUIRE(picture.pixels.size() == std::size_t(picture.width) * picture.height);
            const auto at = [&](int x, int y) { return picture.pixels[std::size_t(y) * picture.width + x]; };
            CHECK(at(picture.hotX, picture.hotY) == 0x00ff00u);
            CHECK(at(picture.hotX - hot + 31, picture.hotY + 31) == 0x00ff00u);
            int sign = 0;
            for (int y = 0; y < picture.hotY; ++y)
                for (int x = 0; x < picture.width; ++x)
                    sign += at(x, y) != 0;
            CHECK(sign > 150);
            for (int x = 0; x < picture.width; ++x)
                CHECK(at(x, picture.hotY - 1) == 0); // просвет между значком и курсором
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
