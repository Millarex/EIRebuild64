# Магия Dejavu 0.12

Разбор исходников EIRebuild64 и установленного MODS/Dejavu. В игре не проверял. Пути C++ от Game/. Числа из res/database.res → spells.sdb, имена и обещания из res/texts.res → spell <код> и modifier <код>. Magic/SpellDatabase.cpp, SSpellDatabase::Load читает прототипы и руны из блоков 1 и 2. Поля заданы в Formats/sdbFormat.cpp, SSDBSpellPrototype::Serialize и SSDBModifier::Serialize. Ниже все 64 прототипа и 87 модификаторов, включая служебные. Готовые комбинации cspells, carmors, cweapons не отдельные прототипы.

## Как читать числа

- Magic/SpellSystem.cpp, CSpell::Setup и CSpellContainer::Recalculate. P — fpEffect до рун, M — fpMana, цена — fpPrice без торговых поправок, R — fpRange, S — fpArea, T — dwNumTargets. Для положительной площади радиус √(S/π). Сначала применяются руны, затем поправки при доставке. Например, Орлиный взор с e0 даёт 2 × 1,25 + 1 = 3,5.
- Units/UnitServerSpells.cpp, CUnitServer::UseSpell, Rpg/RPGSystem.cpp, GetSpellAddonManaBonusMultiplier, Modding/ModPackage.cpp, SpellAddonManaBonus, main.lua, GetManaBonusFromIntelligence и GetManaBonusOnServer → lua/default.lua, GetManaBonus. В SPELLADDON.INI npcsmana=4. Для обычных чар списание M × 25 / текущий интеллект. При интеллекте 50 стрела за 28 стоит 14. При rpgNAWWeaponType == RPGWST_MAGIC эта ветка не списывает запас. Предмет расходует свою M. Оружейные приёмы ниже имеют отдельную цену.
- config/ai.reg, UsePrototypeActionsForMobCast=1. Units/UnitServerSpells.cpp, GetSpellCastTime → Magic/ModSpellRules.h, CastTime. В таблице чтение для action=15, целой головы, без перка и скидки. Реально Float2Int(dwActions × 15/action × perk × k / head). При почти нулевом action вместо 15/action остаётся сам action. head = 0,6 + 0,4 × max(0, HP головы)/максимум, без головы 1. perk = 1 − dwModifier/100 для nPerkExclusive=21, иначе 1. k = 0,8 при наличии владельца и difficulty > 0, иначе 1. Например, 155 превращается в 124 шага (4,092/2,728 с). Units/UnitServerAnimation.cpp, GetCastAnimation определяет кадр выпуска nHit отдельно. Полёт в чтение не включён.
- Запись времени **шаги · обычные/быстрые секунды**. SPELLADDON.INI [speed] normal=normalkey=33, fast=fastkey=22, обе замены включены. UI/I3DScreenMission.cpp, ClockSegmentTime. Действие — поле dwDuration, а не время жизни картинки. Единица у разового удара не означает повторный урон.
- Units/UnitServerSpells.cpp, ScopedRandomSpellPower в UseSpell при MagicRandomLimit ≥ 0 временно меняет P на P × (1 + (rand() − 16384) × limit / 16384). В прочитанных настройках MagicRandom не найден, в таблицах нет разброса.

## Поправка при наложении

Magic/EffectSpell.cpp, CEffectSpell::StartSpell → PrepareControlMagic, Math/NumericPolicy.h, SpellPower и SpellDuration. В SPELLADDON.INI [gameplay] controlmagic=6. В колонке силы P+b число после плюса — фиксированный b из INI. main.lua, GetSpellAdds читает lua/tables.lua, SpellAdds для подсказки через Modding/ModPackage.cpp, SpellTooltip. Не прибавлять его второй раз.

Для stun, weak, feeblemind и slow флаг 11. Если оба участника — юниты, длительность D после рун умножается на 1 + 0,10 × (уровень автора − уровень цели) + 0,06 × (интеллект автора − интеллект цели). Результат ниже 1 даёт ноль, иначе RoundToInt32. Например, при равном уровне и превосходстве на 5 интеллекта парализация длится 39 шагов (1,287/0,858 с). У остальных обработанных эффектов флаг 19 оставляет D как есть.
