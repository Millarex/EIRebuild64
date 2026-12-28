#include "doctest/doctest.h"
#include "Game/Combat/CombatTexts.h"

TEST_SUITE_BEGIN("Тексты о бое");

namespace {
const char* const kReplaced[] = {
    "perk strength_desc", "perk dexterity_desc", "perk intelligence_desc", "perk encumbrance_desc", "perk melee", "perk archery",
    "tutor jmv_help_load_text", "tutor jmv_help_weapon_skill_text", "tutor jmv_help_weapon_numbers_text", "tutor jmv_help_aim_text",
    "tutor jmv_help_precise_text", "tutor zt12_text_screen2", "tutor zt12_text_screen3", "tutor zt12_text_screen4", "tutor zt12_text_screen5",
    "tutor zt14_text_screen1", "tutor zt14_text_screen2", "tutor zt15_text_screen1", "tutor zt15_text_screen3", "tutor zt15_text_screen4",
    "tutor zt17_text_screen2", "tutor it007_text_screen4",
};
bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
}

TEST_CASE("Справка и карточки берут числа из настроек боя")
{
    NewCombat::Settings s;
    CHECK(Has(CombatTexts::Of("tutor zt15_text_screen4", s), u8"голова на 20%"));
    s.headPenalty = 12; s.strengthDamage = 2.5f; s.overloadPenalty = 3; s.backstabDamage = 80;
    CHECK(Has(CombatTexts::Of("tutor zt15_text_screen4", s), u8"голова на 12%"));
    CHECK(Has(CombatTexts::Of("perk strength_desc", s), "2.5%"));
    CHECK(Has(CombatTexts::Of("tutor jmv_help_load_text", s), u8"80%: уворот и скорость ударов -9%."));
    CHECK(Has(CombatTexts::Of("tutor zt15_text_screen1", s), "80%"));
    s.glance = 0;
    CHECK(Has(CombatTexts::Of("tutor zt12_text_screen3", s), u8"проходит мимо"));
}

TEST_CASE("В заменённых текстах нет чисел «Атака» и «Защита», а символы есть в кодировке игры")
{
    const NewCombat::Settings s;
    for (const char* key : kReplaced) {
        const std::string text = CombatTexts::Of(key, s);
        CAPTURE(std::string(key));
        CHECK_FALSE(text.empty());
        CHECK_FALSE(Has(text, u8"Атак"));
        CHECK_FALSE(Has(text, u8"защита -"));
        CHECK_FALSE(Has(text, "#")); // CTextManager принял бы её за команду
        CHECK_FALSE(Has(CombatReport::ToCp1251(text), "?"));
    }
}

TEST_CASE("Имя текста без учёта регистра, остальные тексты мода не трогаем")
{
    NewCombat::Settings s;
    CHECK(CombatTexts::Of("PERK Melee", s) == CombatTexts::Of("perk melee", s));
    CHECK(CombatTexts::Of("tutor zt1_text_screen1", s).empty());
    s.freeChests = false; // замки снова просят навык, как в моде
    CHECK(CombatTexts::Of("tutor zt14_text_screen2", s).empty());
}

TEST_SUITE_END();
