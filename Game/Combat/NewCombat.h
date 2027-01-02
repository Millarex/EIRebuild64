#pragma once
// Новый бой: весь расчёт удара в одном месте, без движка и Lua. Описание: docs/specs/022-new-combat.md.
// Удар и прогноз под курсором берут числа отсюда, тесты: tests/unit/NewCombatTests.cpp.
#include <algorithm>
#include <cmath>
#include <cstring>

namespace NewCombat {

// Порядок как в RPGSystemConsts.h.
enum Part { Head, Body, LeftHand, RightHand, LeftLeg, RightLeg, PartCount };
enum DamageType { Piercing, Slashing, Crushing, PhysicalCount, DamageTypeCount = 7 };
enum class ArmorClass { Light, Medium, Heavy, SuperHeavy };

// Все проценты в пунктах: 10 значит 10%.
struct Settings {
    bool enabled = true;
    // Попадание
    float baseHit = 100, minHit = 5, maxHit = 95;
    float masteryBonus = 10, masterySurplus = 20;    // запас, дающий полную прибавку
    float masteryPenalty = 25, masteryShortage = 40; // нехватка, дающая этот штраф, дальше по 1% за единицу
    float masteryWorst = 60;
    float headPenalty = 20, handPenalty = 10, legPenalty = 10;
    float enemyHit = 75, enemyHitPerAttack = .6f, enemyHitMax = 95;
    float glance = 50;                               // скользящий удар вместо промаха, процент силы; 0: промах без урона
    // Уворот
    float dodgeBase = 5, dodgePerDexterity = 1, dodgeMax = 40;
    float dodgeLight = 10, dodgeMedium = 5, dodgeHeavy = 0, dodgeSuperHeavy = -5;
    float dodgeLegWound = 6;
    float overloadPenalty = 2;                       // за каждые 10% нагрузки сверх половины, уворот и скорость
    float enemyDodge = 5, enemyDodgePerDefense = .6f, enemyDodgeMax = 35;
    // Парирование
    float parryMastery = 10, parryMax = 35;
    // Урон
    float strengthDamage = 2, backstabDamage = 50;
    float critPiercing = 15, critSlashing = 10, critCrushing = 5, critStarterDagger = 10;
    float critPiercingDamage = 25, critDamage = 50, critPiercingArmor = 50;
    // Броня и износ
    float armorPower = 2, crushingArmor = 70;
    float resistancePower = 2;
    float restDelay = 150, restRadius = 25;
    float weaveLoss = 2;
    float arrowActions = 100;
    float runeItemPenalty = 75;
    float weaveMin = 20;
    float weaveGain = 0.25f;
    float weaveMax = 125;
    float speedLoss = 0.25f;
    float speedMin = 80;
    float speedGain = 0.5f;
    float speedMax = 150;
    float errorRate = 1;
    float errorMax = 50;
    float armorWear = 1, shieldWear = 5, weaponWear = .1f;
    // Два оружия
    float pairSpeed = 30, pairMastery = 15;
    // Ручки для подбора сложности, сейчас ничего не меняют: утверждённые числа врагов лежат в Assets/rules/enemies.json
    float enemyDamage = 100;                         // урон врагов, процент от нынешнего
    float enemyHealth = 100;                         // сколько ударов держат враги, процент от нынешнего
    float bowDamage = 100;                           // лук и арбалет отряда. Баланс луков лежит в чертежах, Assets/items/weapons.json
    float enemyCrit = 100;                           // собственный крит врага из мода, процент от его шанса
    float bowMastery = 0;                            // прибавка к рекомендованному мастерству лука и арбалета
    // Щит в руке: лёгкий весит до shieldLight, тяжёлый от shieldHeavy, между ними цена растёт ровно
    float shieldLight = 15, shieldHeavy = 18;
    float shieldLightDodge = 3, shieldHeavyDodge = 7;
    float shieldLightNoise = 10, shieldHeavyNoise = 25;
    // Хромота: сколько от здоровой скорости остаётся с полностью выбитой ногой, процент. Бег при ней не запрещён.
    float lameSpeed = 40;
    // Умения героя, Game/Rpg/Talents.h
    float riposteDamage = 50, reapShare = 50, assassinDamage = 60;
    float bellSeconds = 3, bellPause = 30;
    float rageSeconds = 5, rageSpeed = 33, momentSpeed = 33;
    float surgeonDepth = 50;
    float weaveSpeed = 20, ambushCast = 30;
    float elementSkill = 15, sourceBonus = 15;
    float hunterRange = 3, skinWeight = 25;
    float ambidexterMastery = 3, replyDamage = 50;
    float willGuard = 25, willDiscount = 10, willDiscountMax = 50;
    // Добыча и лагерь. К бою не относятся и действуют, даже если новый бой выключен.
    float veinYield = 100;                           // материал с жил, процент; 0: жилы остаются камнями
    float lootNorm = 100;                            // норма материала с врагов, процент; 0: выпадает всё, как в моде
    float lootDebt = 100;                            // перерасход нормы на новую вещь отдают следующие враги, процент
    float lootQuality = 50;                          // средняя прочность вещей с врагов, процент; 100: как новые
    float bodyCoins = 15;                            // монеты с тел: доля между наименьшим и наибольшим
    float dismantlePrice = 50;                       // цена разборки, процент цены вещи; 0: цены кузнецов из мода
    bool freeChests = true;                          // замки не просят «Ловкость рук», сам навык скрыт
};

inline float Clamp(float value, float low, float high) { return (std::max)(low, (std::min)(high, value)); }

constexpr int SpellLimit = 120;

// Accumulate deltas before applying floors, caps and integer rounding.
struct RuneTotals {
    int added = 0, suppression = 0, targets = 0;
    double mana = 0, power = 0, area = 0, duration = 0, range = 0, speed = 0;
    bool item = false;

    void Add(const char* code, double value, int complexity, double cost) {
        mana += cost;
        if (complexity > 0) added += complexity;
        if (*code == 'm' && code[1] >= '0' && code[1] <= '3' && !code[2] && complexity < 0)
            suppression -= complexity;
        switch (*code) {
        case 'e': power += value; break;
        case 'a': area += value; break;
        case 'd': duration += value; break;
        case 'r': range += code[1] == 'r' ? value : value * 2; break;
        case 'x': if (code[1] == 'a') speed += value / 100; break;
        case 't': targets += int(value); break;
        case 'i': if (code[1] == 't' || code[1] == 'c') item = true; break;
        }
    }
    int Complexity(int base) const { return base + added - (std::min)(added / 2, suppression); }
    float Mana(float base) const { return base + float((std::max)(0., mana)); }
    float Power(float base, float penalty) const {
        return float((std::max)(0., base * (1 + power - (item ? penalty / 100. : 0.))));
    }
    int Actions(int base) const { return (std::max)(1, int(base / (1 + speed) + .5)); }
    float Range(float base) const { return base + float((std::min)(4., range)); }
};

struct Weaving {
    float power, speed, error;
    float Result(float roll) const { return roll < error ? power * .5f : power; }
};

inline Weaving WeaveSpell(const Settings& s, float delta)
{
    const auto factor = [delta](float loss, float gain, float low, float high) {
        return .01f * Clamp(100 + delta * (delta < 0 ? loss : gain), low, high);
    };
    return {factor(s.weaveLoss, s.weaveGain, s.weaveMin, s.weaveMax),
            factor(s.speedLoss, s.speedGain, s.speedMin, s.speedMax),
            Clamp(-delta * s.errorRate, 0, s.errorMax)};
}


// ---------------------------------------------------------------- попадание

// surplus: навык минус рекомендованное мастерство оружия.
inline float Mastery(const Settings& s, float surplus)
{
    if (surplus >= 0) return s.masterySurplus > 0 ? s.masteryBonus * (std::min)(1.f, surplus / s.masterySurplus) : s.masteryBonus;
    const float shortage = -surplus;
    if (shortage <= s.masteryShortage) return -s.masteryPenalty * shortage / s.masteryShortage;
    return -(std::min)((std::max)(s.masteryWorst, s.masteryPenalty), s.masteryPenalty + shortage - s.masteryShortage);
}

inline float PartPenalty(const Settings& s, int part)
{
    switch (part) {
    case Head: return s.headPenalty;
    case LeftHand: case RightHand: return s.handPenalty;
    case LeftLeg: case RightLeg: return s.legPenalty;
    default: return 0;
    }
}

// Меткость: сколько процентов остаётся до уворота цели и поправки на часть тела.
inline float HeroAccuracy(const Settings& s, float surplus) { return s.baseHit + Mastery(s, surplus); }
inline float EnemyAccuracy(const Settings& s, float attack)
{
    return (std::min)(s.enemyHitMax, s.enemyHit + s.enemyHitPerAttack * attack);
}

// aimed: часть тела выбрал игрок. Случайная часть попадание не ухудшает.
inline float HitChance(const Settings& s, float accuracy, float dodge, int part, bool aimed, bool backstab)
{
    if (backstab) return 100;
    return Clamp(accuracy - dodge - (aimed ? PartPenalty(s, part) : 0), s.minHit, s.maxHit);
}

// Удар, которому не хватило меткости, не пропадает, а скользит: проходит доля силы (решение пользователя 27.12.2026, после аудита боя).
// Шанс попасть поэтому значит шанс полного удара.
inline float GlanceShare(const Settings& s) { return Clamp(s.glance, 0, 95) * .01f; }

// ---------------------------------------------------------------- уворот и скорость

// load: доля от предельного груза. Возвращает штраф в процентах.
inline float Overload(const Settings& s, float load) { return (std::max)(0.f, load - .5f) * 10 * s.overloadPenalty; }

inline float ArmorDodge(const Settings& s, ArmorClass armor)
{
    switch (armor) {
    case ArmorClass::Medium: return s.dodgeMedium;
    case ArmorClass::Heavy: return s.dodgeHeavy;
    case ArmorClass::SuperHeavy: return s.dodgeSuperHeavy;
    default: return s.dodgeLight;
    }
}

struct Worn { ArmorClass head = ArmorClass::Light, body = ArmorClass::Light, legs = ArmorClass::Light; };

// «Вторая кожа»: доспех на ступень легче.
inline ArmorClass Lighter(ArmorClass armor) { return armor == ArmorClass::Light ? armor : ArmorClass(int(armor) - 1); }
inline Worn Lighter(const Worn& worn) { return {Lighter(worn.head), Lighter(worn.body), Lighter(worn.legs)}; }

// Щит в руке мешает уворачиваться и шумит. weight: вес щита, light и heavy: цена лёгкого и тяжёлого.
inline float ShieldCost(const Settings& s, float weight, float light, float heavy)
{
    if (weight <= s.shieldLight || s.shieldHeavy <= s.shieldLight) return weight < s.shieldHeavy || weight <= s.shieldLight ? light : heavy;
    return light + (heavy - light) * Clamp((weight - s.shieldLight) / (s.shieldHeavy - s.shieldLight), 0, 1);
}
inline float ShieldDodge(const Settings& s, float weight) { return ShieldCost(s, weight, s.shieldLightDodge, s.shieldHeavyDodge); }
inline float ShieldNoise(const Settings& s, float weight) { return ShieldCost(s, weight, s.shieldLightNoise, s.shieldHeavyNoise); }

// Смешанный доспех: грудь весит половину, ноги 35%, шлем 15%.
inline float ArmorDodge(const Settings& s, const Worn& worn)
{
    return .15f * ArmorDodge(s, worn.head) + .5f * ArmorDodge(s, worn.body) + .35f * ArmorDodge(s, worn.legs);
}

// Врагу доспех и щит мешают уворачиваться так же, как герою. Лёгкий доспех у него уже в основе, поэтому считается разница с лёгким.
// shield: цена щита, ноль без него.
inline float GearBurden(const Settings& s, const Worn& worn, float shield) { return s.dodgeLight - ArmorDodge(s, worn) + shield; }

// Формы брони мода названы по весу: vl и l лёгкие, m средние, h тяжёлые, vh сверхтяжёлые.
// weight: вес формы нагрудника, для вещей с другими именами.
inline ArmorClass ArmorClassOf(const char* shape, float plateWeight)
{
    if (shape && *shape) {
        const auto at = [shape](int i) { return char(shape[i] | 32); };
        const bool very = at(0) == 'v';
        const char weight = at(very ? 1 : 0);
        // Дальше идёт буква материала: ткань, мех, кожа, шкура, металл, камень.
        const char material = weight == ' ' ? ' ' : at(very ? 2 : 1);
        bool named = false;
        for (const char* m = "cflhms"; *m; ++m) named = named || *m == material;
        if (named) {
            if (weight == 'h') return very ? ArmorClass::SuperHeavy : ArmorClass::Heavy;
            if (weight == 'm' && !very) return ArmorClass::Medium;
            if (weight == 'l') return ArmorClass::Light;
        }
    }
    if (plateWeight >= 28) return ArmorClass::SuperHeavy;
    if (plateWeight >= 20) return ArmorClass::Heavy;
    return plateWeight >= 16 ? ArmorClass::Medium : ArmorClass::Light;
}

// legs: доля здоровья ног, 1 = целы. grace: сила «Грациозности».
inline float HeroDodge(const Settings& s, float dexterity, float armorDodge, float load, float legs, float grace)
{
    const float value = s.dodgeBase + s.dodgePerDexterity * (std::max)(0.f, dexterity - 25) + armorDodge
        - Overload(s, load) - s.dodgeLegWound * (1 - Clamp(legs, 0, 1)) + grace;
    return Clamp(value, 0, s.dodgeMax);
}

// gear: сколько отнимают доспех и щит, GearBurden.
inline float EnemyDodge(const Settings& s, float defense, float gear, float legs, float grace)
{
    const float value = Clamp(s.enemyDodge + s.enemyDodgePerDefense * defense, 0, s.enemyDodgeMax) - gear;
    return Clamp(value - s.dodgeLegWound * (1 - Clamp(legs, 0, 1)) + grace, 0, s.dodgeMax);
}

inline float SpeedMultiplier(const Settings& s, float load) { return Clamp(1 - Overload(s, load) * .01f, .1f, 1); }

// Великана парировать нечем, такой удар держит только щит. Имена рас из базы юнитов.
inline bool IsGiant(const char* race)
{
    static const char* const names[] = {"Cyclope", "Dragon", "Ogre", "Troll", "Golem", "FinalGolem", "Elemental",
        "RubyMechanism", "BoneHorror"};
    for (const char* name : names) if (race && !std::strncmp(race, name, std::strlen(name))) return true;
    return false;
}

// Глефа в базе колющая, а должна рубить.
inline int WeaponType(const char* shape, int type) { return shape && !std::strcmp(shape, "2h guan dao") && type == Piercing ? int(Slashing) : type; }

// Очки действия одного удара парой: среднее двух рук, на pairSpeed чаще.
inline float PairPoints(const Settings& s, float right, float left) { return (right + left) * .5f / (1 + s.pairSpeed * .01f); }

// ---------------------------------------------------------------- парирование

// weapon: шанс самого оружия. Оружие без парирования мастерством не спасти.
inline float Parry(const Settings& s, float weapon, float surplus)
{
    if (weapon <= 0) return 0;
    const float mastery = s.masterySurplus > 0 ? Clamp(surplus / s.masterySurplus, -1, 1) : 0;
    return Clamp(weapon + s.parryMastery * mastery, 0, s.parryMax);
}

inline float ParryBoth(const Settings& s, float right, float left)
{
    return (std::min)(s.parryMax, 100 - (100 - right) * (100 - left) * .01f);
}

// ---------------------------------------------------------------- урон

struct Damage { float low = 0, high = 0; };

// Множитель силы. Луку и арбалету сила не нужна.
inline float Strength(const Settings& s, float strength, bool uses)
{
    return uses ? (std::max)(.1f, 1 + (strength - 25) * s.strengthDamage * .01f) : 1;
}

// Нехватка мастерства опускает только минимум, до половины максимума. constant: арбалет.
inline Damage DamageRange(const Settings& s, Damage weapon, float multiplier, float surplus, bool constant)
{
    Damage result{weapon.low * multiplier, weapon.high * multiplier};
    if (!constant && surplus < 0 && s.masteryShortage > 0) {
        const float share = (std::min)(1.f, -surplus / s.masteryShortage);
        const float worst = (std::min)(result.low, result.high * .5f);
        result.low += (worst - result.low) * share;
    }
    return result;
}

inline float CritChance(const Settings& s, int type)
{
    return type == Piercing ? s.critPiercing : type == Slashing ? s.critSlashing : type == Crushing ? s.critCrushing : 0;
}

// Крит и внезапная атака (backstab) складываются, а не перемножаются.
inline float DamageMultiplier(const Settings& s, int type, bool crit, bool backstabPays)
{
    return 1 + ((backstabPays ? s.backstabDamage : 0) + (crit ? type == Piercing ? s.critPiercingDamage : s.critDamage : 0)) * .01f;
}

// ---------------------------------------------------------------- броня

struct Passed {
    float hit = 0;      // удар до брони
    float armor = 0;    // броня с учётом типа и крита
    float damage = 0;   // прошло, 0 = поглощено
    float absorbed = 0; // осталось в броне
};

// Физический урон.
inline Passed Physical(const Settings& s, float hit, float armor, int type, bool crit)
{
    Passed result;
    result.hit = (std::max)(0.f, hit);
    armor = (std::max)(0.f, armor);
    if (type == Crushing) armor *= s.crushingArmor * .01f;
    if (type == Piercing && crit) armor *= 1 - s.critPiercingArmor * .01f;
    result.armor = armor;
    if (result.hit <= 0) return result;
    result.damage = result.hit * result.hit / (result.hit + s.armorPower * armor);
    if (result.damage < 1) result.damage = 0;
    result.absorbed = result.hit - result.damage;
    return result;
}

inline float Concentration(float experience, float intelligence, float source)
{
    const double base = 36 * std::pow((std::max)(0.f, experience) / 500., std::log(1.10) / std::log(1.61)) - 4.48;
    return float((std::max)(0., base) * intelligence / 25 * source);
}

constexpr float Recovery = .017f;
constexpr float RestFactor = 5;
inline bool RestReady(const Settings& s, long long elapsed) { return elapsed >= int(s.restDelay); }
inline bool PreventsRest(const Settings& s, float distanceSquared) { return distanceSquared <= s.restRadius * s.restRadius; }

inline float Resistance(float common, float mixed, float worn)
{
    return (std::max)(0.f, common - mixed + worn);
}

// Для зоны hit уже содержит долю импульса. Щит и защита работают на полную силу заклинания.
inline float MagicHit(const Settings& s, float hit, float armor, float block = 0, float fraction = 1)
{
    if (fraction <= 0) return 0;
    const float d = hit / fraction - block * .5f;
    return d > 0 ? fraction * d * d / (d + s.resistancePower * (std::max)(0.f, armor)) : 0;
}

// ---------------------------------------------------------------- удар целиком

struct Strike {
    float accuracy = 100, accuracyBonus = 0; // бонус умения
    Damage damage;                           // после силы, мастерства и заклинаний
    float share[DamageTypeCount] = {1};      // доли типов урона
    float critChance = 0;
    float critPower = -1;                    // собственная сила крита врага, меньше нуля = по типу урона
    bool backstab = false, backstabPays = true, backstabCrits = false; // двуручное, лук, посох; кинжал
    bool unparried = false;                  // стрела или великан
    bool aimed = false;
    int part = Body;
    float critRoll = 100;                    // бросок крита делается при замахе, сравнивается при ударе
    float power = 1, ambush = 1;             // «Зуб за зуб» и «Убийца»: множитель удара и только внезапной атаки
    bool reply = false;                      // ответ второй рукой, новых ответов не вызывает
    bool surgeon = false;                    // «Хирург»: раны рук и ног глубже. Только ближний бой
    bool steady = false;                     // «Твёрдая рука»: скользящий выстрел не уходит из выбранной части тела
    float glance = 1;                        // меньше единицы: удар вышел скользящим, это доля его силы. Крита у него нет
};

struct Target {
    float dodge = 0, parry = 0, blockChance = 0, block = 0;
    float armor[PartCount][DamageTypeCount] = {};
    float guard = 1;                         // «Железная воля»: доля прошедшего урона
};

// Шанс именно этого удара.
inline float HitChance(const Settings& s, const Strike& strike, const Target& target, int part)
{
    return HitChance(s, strike.accuracy + strike.accuracyBonus, target.dodge, part, strike.aimed, strike.backstab);
}

inline int MainType(const Strike& strike)
{
    return int(std::max_element(strike.share, strike.share + DamageTypeCount) - strike.share);
}

// Собственный крит врага из таблиц мода. Берётся, если он чаще, чем крит оружия: шансы не складываются.
inline void OwnCrit(const Settings& s, Strike& strike, float chance, float power)
{
    chance = Clamp(chance * s.enemyCrit * .01f, 0, 100);
    if (chance <= strike.critChance) return;
    strike.critChance = chance;
    strike.critPower = (std::max)(0.f, power);
}

// Скользящий удар соскальзывает в корпус, у всех и с любым оружием (решение пользователя 28.12.2026).
inline int LandingPart(const Strike& strike, int part, bool glanced)
{
    return glanced && !(strike.aimed && strike.steady) ? int(Body) : part;
}

// Удар целиком: крит и внезапная атака складываются. Половину брони не видит только крит оружия.
inline float DamageMultiplier(const Settings& s, const Strike& strike, bool crit, bool backstab)
{
    const bool pays = backstab && strike.backstabPays;
    const float talents = strike.power * strike.glance * (backstab ? strike.ambush : 1);
    if (crit && strike.critPower >= 0) return (DamageMultiplier(s, MainType(strike), false, pays) + strike.critPower * .01f) * talents;
    return DamageMultiplier(s, MainType(strike), crit, pays) * talents;
}
inline bool CritPierces(const Strike& strike, bool crit) { return crit && strike.critPower < 0; }

inline float CritChance(const Strike& strike)
{
    if (strike.glance < 1) return 0;
    return strike.backstab ? strike.backstabCrits ? 100.f : 0.f : strike.critChance;
}

// Скорость действий без раны руки и заклинаний ускорения и замедления (RecalcUnitStatsJmv).
inline float RestedAction(float action, float wound, float haste)
{
    return (std::max)(1.f, (action - haste) / (wound > 0 ? wound : 1));
}
// Полное здоровье без Усиления и Ослабления: в моде каждая единица даёт полпроцента.
inline float RestedHealth(float health, float strengthen) { return health / (std::max)(.05f, 1 + strengthen * .005f); }

// ---------------------------------------------------------------- исход удара

struct Outcome {
    bool hit = false;     // задел, хотя бы скользящим
    bool glanced = false; // скользящий: полный удар не вышел
    bool parried = false, blocked = false, crit = false;
    int part = Body;
    float raw = 0, damage = 0, absorbed = 0;
};

// Удар дошёл до цели и не отбит: сколько пройдёт сквозь щит и броню части тела.
inline float Pass(const Settings& s, const Strike& strike, const Target& target, int part, float raw, float block, bool crit,
                  float* absorbed = nullptr)
{
    float total = 0;
    for (int type = 0; type < DamageTypeCount; ++type) {
        const float hit = raw * strike.share[type];
        if (hit <= 0) continue;
        if (type < PhysicalCount) {
            const Passed passed = Physical(s, hit - block, target.armor[part][type], type, CritPierces(strike, crit));
            total += passed.damage;
            if (absorbed) *absorbed += passed.absorbed;
        } else total += MagicHit(s, hit, target.armor[part][type], block);
    }
    return total * target.guard;
}

// Автовыбор части тела, 20 ячеек: корпус 35%, левая нога 20%, правая 15%, голова и руки по 10%.
inline int RandomPart(int cell)
{
    static const int parts[20] = {Head, Head, Body, Body, Body, Body, Body, Body, Body, LeftHand, LeftHand,
        RightHand, RightHand, LeftLeg, LeftLeg, LeftLeg, LeftLeg, RightLeg, RightLeg, RightLeg};
    return parts[cell % 20];
}

// roll(): равномерное число от 0 до 100, 100 не входит. Долг бойца перед ударом лежит в strike.
template<class Roll> Outcome Resolve(const Settings& s, const Strike& strike, const Target& target, Roll&& roll)
{
    Outcome result;
    result.part = strike.aimed ? strike.part : RandomPart(int(roll() * .2f));
    const float critRoll = roll(), strength = roll() * .01f;
    Strike blow = strike;
    result.glanced = roll() >= HitChance(s, strike, target, result.part);
    if (result.glanced) blow.glance = GlanceShare(s);
    result.hit = blow.glance > 0;
    if (!result.hit) return result;
    result.part = LandingPart(strike, result.part, result.glanced);
    result.crit = critRoll < CritChance(blow);
    result.raw = (blow.damage.low + (blow.damage.high - blow.damage.low) * strength) * DamageMultiplier(s, blow, result.crit, blow.backstab);
    result.parried = roll() < (strike.unparried || strike.backstab ? 0 : target.parry);
    if (result.parried) return result;
    result.blocked = !strike.backstab && roll() < target.blockChance;
    result.damage = Pass(s, strike, target, result.part, result.raw, result.blocked ? target.block : 0, result.crit, &result.absorbed);
    return result;
}

struct Forecast {
    float chance = 0;       // полный удар дойдёт: выйдет и не будет отбит
    float hit = 0;          // полный удар, без парирования. Остальные скользящие
    float low = 0, high = 0; // урон без крита и щита, внезапная атака с положенной прибавкой
};

// Меч: среднее по случайным частям. Человечек: выбранная часть.
inline Forecast Predict(const Settings& s, const Strike& strike, const Target& target)
{
    Forecast result;
    const bool crit = CritChance(strike) >= 100;
    const float multiplier = DamageMultiplier(s, strike, crit, strike.backstab);
    const auto add = [&](int part, float weight) {
        result.hit += weight * HitChance(s, strike, target, part);
        result.low += weight * Pass(s, strike, target, part, strike.damage.low * multiplier, 0, crit);
        result.high += weight * Pass(s, strike, target, part, strike.damage.high * multiplier, 0, crit);
    };
    if (strike.aimed) add(strike.part, 1);
    else {
        static const float weights[PartCount] = {.1f, .35f, .1f, .1f, .2f, .15f};
        for (int part = 0; part < PartCount; ++part) add(part, weights[part]);
    }
    result.chance = result.hit * (1 - (strike.unparried || strike.backstab ? 0 : target.parry) * .01f);
    return result;
}

} // namespace NewCombat
