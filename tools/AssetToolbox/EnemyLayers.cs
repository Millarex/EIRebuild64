using System.Globalization;
using System.Text.Json;

namespace EIRebuild64.AssetToolbox;

/// <summary>Раздел layers в rules/enemies.json. Health: процент здоровья героя, Tolerance: допуск роли в пунктах.</summary>
public sealed record LayerRules(double Health, double Fist, double Tolerance, double LeastBlows);

/// <summary>Что у врага в руках и на теле.</summary>
public sealed record Outfit(string Weapon, string Second, IReadOnlyList<string> Wears)
{
    public static Outfit Of(Asset asset) => new(asset.Values["weapon"].GetString()!, asset.Values["weapon2"].GetString()!, Texts(asset.Values["wears"]));
    public static string[] Texts(JsonElement list) => [.. list.EnumerateArray().Select(item => item.GetString()!)];
    public IEnumerable<string> Items => new[] { Weapon, Second }.Concat(Wears).Where(name => name.Length > 0);
}

/// <summary>Враг, собранный из слоёв. Notes: чего расчёт не видит.</summary>
public sealed record Enemy(Asset Asset, Outfit Outfit, string Role, Fighter Body, HeroStep Step, Fighter Hero, float AttackRange, IReadOnlyList<string> Notes);

/// <summary>
/// Собирает врага из слоёв: голый враг, шкура, броня, оружие. Правила: tools/AssetToolbox/docs/enemies.md.
/// Так собирается враг, у которого не записано health. Скрытых множителей нет: вещь у врага та же, что у героя.
/// </summary>
public sealed class EnemyLayers(AssetSet assets, ItemCatalog items)
{
    const int Humanoid = 50, Head = 0, Body = 1, LeftHand = 2, RightHand = 3, LeftLeg = 4, RightLeg = 5, Physical = 3, Piercing = 0, Slashing = 1, Crushing = 2;
    // Номера классов оружия: Game/Rpg/RPGSystemConsts.h, ERPGWeaponTypes.
    const int Bow = 5, Crossbow = 6, ShortStaff = 11, LongStaff = 15;
    static readonly int[] TwoHanded = [Bow, Crossbow, 10, 12, 13, 14, LongStaff];
    // Правила удара, как в NewCombat::Settings.
    const float EnemyHit = 75, HitPerAttack = .6f, MostHit = 95, EnemyDodge = 5, DodgePerDefense = .6f, MostDodge = 35, MostParry = 35, StrengthDamage = 2, StrengthFrom = 25;
    static readonly float[] CritChance = [15, 10, 5, 0, 0, 0, 0];
    // Доспех и щит мешают уворачиваться, как герою: ArmorDodge, ShieldDodge и GearBurden в NewCombat.h. Лёгкий доспех ничего не отнимает, каждый класс тяжелее ещё 5.
    const float DodgePerClass = 5, ShieldLight = 15, ShieldHeavy = 18, ShieldLightDodge = 3, ShieldHeavyDodge = 7;
    // Пара: Settings::pairSpeed и pairMastery.
    const float PairSpeed = 30, PairMastery = 15;
    const float Actions = 10, ActionsPerDexterity = .2f, Ticks = 15;
    // Кинжал начинающего: меткость с нехваткой мастерства 8. Урон гуляет на 9% в обе стороны.
    const float HeroAccuracy = 95, HeroCrit = 10, HeroSpread = .09f;

    EnemyRoles Roles => assets.Rules.Roles;
    LayerRules Rules => assets.Rules.Layers;

    static float Number(Asset asset, string key) => asset.Values[key].GetSingle();
    static int Whole(Asset asset, string key) => asset.Values[key].GetInt32();
    static float[] Numbers(Asset asset, string key) => [.. asset.Values[key].EnumerateArray().Select(value => value.GetSingle())];

    public static bool CanWear(Asset asset) => Whole(asset.Species!, "typeId") == Humanoid;
    public static bool IsShield(Asset form) => form.Values["type"].GetString() == "shield";
    public static bool IsTwoHanded(Asset form) => TwoHanded.Contains(Whole(form, "typeId"));
    public static bool IsShooter(Asset form) => Whole(form, "typeId") is Bow or Crossbow;
    public static bool IsStaff(Asset form) => Whole(form, "typeId") is ShortStaff or LongStaff;
    public static bool IsMelee(Asset form) => !IsShield(form) && !IsShooter(form) && !IsStaff(form) && form.Values["damage"][0].GetDouble() > 0;
    /// <summary>Какое мастерство просит оружие: доля формы и доля материала.</summary>
    public static float Mastery(Asset form, Asset material) => Number(form, "mastery") + Number(material, "mastery");
    /// <summary>Паре нужно больше мастерства, как у героя.</summary>
    public static float Mastery(Asset form, Asset material, bool pair) => Mastery(form, material) + (pair ? PairMastery : 0);
    /// <summary>Навык, которым враг держит это оружие.</summary>
    public static float Skill(Asset asset, Asset form) => Number(asset, IsShooter(form) || IsStaff(form) ? "perkArchery" : "perkMelee");

    /// <summary>Почему врага нельзя собрать с такими вещами. Пусто: можно.</summary>
    public IEnumerable<string> Mistakes(Asset asset, Outfit outfit, string role)
    {
        if (role.Length == 0) yield return "враг без health собирается из слоёв, ему нужна роль role. Если собирать не надо, запишите health";
        else if (!Roles.Losses.ContainsKey(role)) yield return $"роли {role} нет в rules/enemies.json. Есть: {string.Join(", ", Roles.Losses.Keys)}";
        if (Whole(asset, "tier") > Roles.Heroes[^1].Tier) yield return $"собирать врага можно до ступени {Roles.Heroes[^1].Tier}: дальше в rules/enemies.json нет героя";
        if (Whole(asset, "heroBlow") >= Physical) yield return "heroBlow: 0 колющий, 1 рубящий или 2 дробящий";
        if (Number(asset, "ownDamage") != 100) yield return "ownDamage у собранного врага не действует: скрытых множителей урона нет. Меняйте оружие или damage";
        foreach (var (slot, name) in new[] { ("weapon", outfit.Weapon), ("weapon2", outfit.Second) })
        {
            if (name.Length == 0) continue;
            if (items.Weapon(name) is null) yield return $"{slot}: оружия \"{name}\" нет в базе";
        }
        if (items.Weapon(outfit.Weapon) is { } main && IsShield(main.Form)) yield return $"weapon: \"{outfit.Weapon}\" это щит, его место в weapon2";
        if (outfit.Second.Length > 0 && !CanWear(asset)) yield return "weapon2: этого врага нельзя переодеть, второе оружие и щит ему не дать";
        if (outfit.Second.Length > 0 && items.Weapon(outfit.Weapon) is { } right && IsTwoHanded(right.Form)) yield return $"weapon2: \"{outfit.Weapon}\" держат двумя руками";
        if (items.Weapon(outfit.Second) is { } other && !IsShield(other.Form) && !IsMelee(other.Form)) yield return $"weapon2: \"{outfit.Second}\" не бьёт вблизи, в пару не годится";
        else if (items.Weapon(outfit.Second) is { } large && IsTwoHanded(large.Form)) yield return $"weapon2: \"{outfit.Second}\" держат двумя руками, в пару не годится";
        if (outfit.Second.Length > 0 && outfit.Weapon.Length == 0) yield return "weapon2: в правой руке пусто, запишите оружие в weapon";
        if (outfit.Wears.Count > 0 && !CanWear(asset)) yield return "wears: этого врага нельзя переодеть, одежду и броню носят только гуманоиды";
        else foreach (var name in outfit.Wears)
        {
            if (items.Wear(name) is null) yield return $"wears: брони \"{name}\" нет в базе";
        }
        if (outfit.Weapon.Length == 0 && !CanWear(asset) && Numbers(asset, "damage")[1] <= 0) yield return "нет ни оружия weapon, ни родного урона damage";
    }

    /// <summary>kind: поправка здоровья вида, процент.</summary>
    public Enemy Assemble(Asset asset, Outfit outfit, string role, double kind)
    {
        var notes = new List<string>();
        var step = Roles.HeroOf(Number(asset, "tier"));
        var health = Math.Max(1, (float)Math.Round(step.Health * Rules.Health / 100 * kind / 100 * Number(asset, "ownHealth") / 100, MidpointRounding.AwayFromZero));
        float strength = Number(asset, "strength"), attack = Number(asset, "attack"), defense = Number(asset, "defense");
        var weapon = outfit.Weapon.Length > 0 ? items.Weapon(outfit.Weapon) : null;
        var second = outfit.Second.Length > 0 ? items.Weapon(outfit.Second) : null;
        var held = CanWear(asset);
        if (attack <= 0) attack = weapon is { } a ? Skill(asset, a.Form) + Number(a.Form, "attack") : Number(asset, "perkMelee");
        if (defense <= 0) defense = Number(asset, "perkMelee") + (weapon is { } d ? Number(d.Form, "defense") : 0) + (second is { } e ? Number(e.Form, "defense") : 0);

        float[] range, share;
        float actions, parry = 0, blockChance = 0, block = 0, shieldBurden = 0, crit = 0, distance;
        var muscle = 1 + (strength - StrengthFrom) * StrengthDamage / 100;
        if (weapon is var (form, material))
        {
            (range, share) = Strike(form, material, muscle);
            (actions, distance) = (Number(form, "actions"), Number(form, "range"));
            if (held) (parry, crit) = (Parry(form, material), CritChance[MainType(share)]);
            if (IsShooter(form)) notes.Add("стрельба на подходе не посчитана");
            if (IsStaff(form)) notes.Add("посох посчитан как обычный удар");
        }
        else
        {
            range = Numbers(asset, "damage");
            share = Numbers(asset.Species!, "attackShare");
            (actions, distance) = (Number(asset, "attackCost"), Number(asset, "attackRange"));
            if (range[1] <= 0)
            {
                range = [(float)Rules.Fist * .95f, (float)Rules.Fist * 1.05f];
                share = new float[Fighter.Types];
                share[Crushing] = 1;
            }
            // Растёт ли родная стихия от силы, не решено. Пока нет.
            if (share.Skip(Physical).Sum() <= 0) range = [.. range.Select(value => value * muscle)];
            else notes.Add("родная стихия от силы не растёт");
            if (distance > 1) notes.Add("удары издали на подходе не посчитаны");
        }
        Fighter? leftHand = null;
        if (second is var (left, leftMaterial) && held)
        {
            if (IsShield(left))
            {
                (blockChance, block) = (Math.Clamp(Number(left, "blockChance") * Number(leftMaterial, "blockChance"), 0, 100), Number(left, "blockPower") * Number(leftMaterial, "blockPower"));
                var weight = Math.Clamp((Number(left, "weight") * Number(leftMaterial, "weight") - ShieldLight) / (ShieldHeavy - ShieldLight), 0, 1);
                shieldBurden = ShieldLightDodge + (ShieldHeavyDodge - ShieldLightDodge) * weight;
            }
            else
            {
                // Руки бьют по очереди, на PairSpeed чаще: NewCombat::PairPoints и ParryBoth.
                var (leftRange, leftShare) = Strike(left, leftMaterial, muscle);
                leftHand = new() { Low = leftRange[0], High = leftRange[1], Share = leftShare, CritChance = CritChance[MainType(leftShare)] };
                actions = (actions + Number(left, "actions")) / 2 / (1 + PairSpeed / 100);
                parry = Math.Min(MostParry, 100 - (100 - parry) * (100 - Parry(left, leftMaterial)) / 100);
            }
        }
        if (asset.Values["spells"].GetArrayLength() > 0 || outfit.Weapon.Contains('[') || outfit.Second.Contains('[')) notes.Add("заклинания и приёмы не посчитаны");

        // Свой крит врага берётся вместо крита оружия, если он чаще: NewCombat::OwnCrit.
        (float Chance, float Power) Crit(float weapon) => Number(asset, "critChance") > weapon ? (Number(asset, "critChance"), Math.Max(0, Number(asset, "critPower"))) : (weapon, -1);
        (crit, var critPower) = Crit(crit);
        var accuracy = Math.Min(MostHit, EnemyHit + HitPerAttack * attack);
        if (leftHand is not null)
        {
            var (chance, power) = Crit(leftHand.CritChance);
            leftHand = leftHand with { Accuracy = accuracy, CritChance = chance, CritPower = power };
        }

        var body = new Fighter
        {
            Health = health, Period = MathF.Floor(actions * Ticks / (Actions + ActionsPerDexterity * Number(asset, "dexterity"))), Fear = EnemyRoles.IsAfraid(asset) ? (float)EnemyRoles.Fear : 0,
            Accuracy = accuracy, Low = range[0], High = range[1], Share = share, CritChance = crit, CritPower = critPower,
            Dodge = Math.Max(0, Math.Clamp(EnemyDodge + DodgePerDefense * defense, 0, MostDodge) - ArmorBurden(outfit) - shieldBurden), Parry = parry, BlockChance = blockChance, Block = block, Armor = Armor(asset, outfit), Left = leftHand,
        };
        return new(asset, outfit, role, body, step, HeroOf(step, Whole(asset, "heroBlow")), distance, notes);
    }

    /// <summary>Удар вещью, как у героя: предмет, материал и сила.</summary>
    static (float[] Range, float[] Share) Strike(Asset form, Asset material, float muscle)
    {
        var power = Number(material, "damage") * (IsShooter(form) || IsStaff(form) ? 1 : muscle);
        var share = Numbers(form, "damageShare");
        // Глефа в базе колющая, а рубит: NewCombat::WeaponType.
        if (form.RowName == "2h guan dao") (share[Slashing], share[Piercing]) = (share[Slashing] + share[Piercing], 0);
        return ([.. Numbers(form, "damage").Select(value => value * power)], share);
    }

    static float Parry(Asset form, Asset material) => Math.Clamp(Number(form, "parryChance") * Number(material, "parryChance"), 0, MostParry);

    static int MainType(float[] share) => Array.IndexOf(share, share.Max());

    /// <summary>Шкура и броня складываются. Куда идёт защита вещи: WornArmor в NewCombatRules.cpp.</summary>
    float[,] Armor(Asset asset, Outfit outfit)
    {
        var armor = new float[Fighter.Parts, Fighter.Types];
        var shares = Numbers(asset.Species!, "defenseShare");
        for (var part = 0; part < Fighter.Parts; part++)
            for (var type = 0; type < Fighter.Types; type++) armor[part, type] = shares[type] * Number(asset, "armor");
        foreach (var name in outfit.Wears)
        {
            if (items.Wear(name) is not var (form, material)) continue;
            var absorption = Numbers(material, "absorption");
            void Add(int part, float[] layer)
            {
                for (var type = 0; type < Fighter.Types; type++) armor[part, type] += layer[type] * absorption[type];
            }
            if (form.Slot == "helm") Add(Head, form.Outer);
            if (form.Slot is "plate" or "shirt") Add(Body, form.Outer);
            if (form.Slot is "plate" or "shirt" or "gloves") { Add(LeftHand, form.Inner); Add(RightHand, form.Inner); }
            if (form.Slot is "leggings" or "pants" or "boots") { Add(LeftLeg, form.Inner); Add(RightLeg, form.Inner); }
        }
        return armor;
    }

    /// <summary>Сколько уворота отнимает доспех. Место занимает самая тяжёлая вещь: WornOf в NewCombatRules.cpp.</summary>
    float ArmorBurden(Outfit outfit)
    {
        int head = 0, body = 0, legs = 0;
        foreach (var name in outfit.Wears)
        {
            if (items.Wear(name) is not var (form, _)) continue;
            var weight = ArmorClass(form);
            if (form.Slot == "helm") head = Math.Max(head, weight);
            if (form.Slot is "plate" or "shirt") body = Math.Max(body, weight);
            if (form.Slot is "leggings" or "pants" or "boots") legs = Math.Max(legs, weight);
        }
        return DodgePerClass * (.15f * head + .5f * body + .35f * legs);
    }

    /// <summary>0 лёгкий, 1 средний, 2 тяжёлый, 3 сверхтяжёлый: ArmorClassOf в NewCombat.h.</summary>
    static int ArmorClass(ArmorForm form)
    {
        var name = form.Name.ToLowerInvariant();
        var very = name.StartsWith('v');
        var letters = very ? name[1..] : name;
        if (letters.Length > 1 && "cflhms".Contains(letters[1]))
        {
            if (letters[0] == 'h') return very ? 3 : 2;
            if (letters[0] == 'm' && !very) return 1;
            if (letters[0] == 'l') return 0;
        }
        return form.Weight >= 28 ? 3 : form.Weight >= 20 ? 2 : form.Weight >= 16 ? 1 : 0;
    }

    /// <summary>blow: каким ударом бьёт. От скелета герой берёт меч, а не кинжал.</summary>
    static Fighter HeroOf(HeroStep step, int blow)
    {
        var share = new float[Fighter.Types];
        share[blow] = 1;
        var armor = new float[Fighter.Parts, Fighter.Types];
        for (var part = 0; part < Fighter.Parts; part++)
            for (var type = 0; type < Physical; type++) armor[part, type] = (float)step.Armor;
        var damage = (float)step.Damage;
        return new() { Health = (float)step.Health, Period = (float)step.Period, Accuracy = HeroAccuracy, Low = damage * (1 - HeroSpread), High = damage * (1 + HeroSpread), Share = share, CritChance = HeroCrit, Dodge = (float)step.Dodge, Armor = armor };
    }

    /// <summary>О чём предупредить: вещь не нарисуется, роль не сошлась или враг слишком хрупкий.</summary>
    public IEnumerable<string> Doubts(Enemy enemy, FightResult fight)
    {
        var unseen = Unseen(enemy.Asset, enemy.Outfit).ToArray();
        if (unseen.Length > 0) yield return $"у этой модели нет детали для \"{string.Join("\", \"", unseen)}\", в игре их не будет видно";
        if (Roles.IsBeyond(enemy.Role))
        {
            if (fight.Wins > .5f) yield return $"герой побеждает в {Percent(fight.Wins)} боёв, а роль {enemy.Role} значит, что враг не по силам";
        }
        else if (enemy.Role.Length > 0 && Math.Abs(100 * fight.Loss - Goal(enemy.Role)) > Rules.Tolerance)
            yield return $"снимает {Percent(fight.Loss)} здоровья героя, а роль {enemy.Role} обещает {Goal(enemy.Role):0}%";
        if (fight.Blows < Rules.LeastBlows) yield return $"умирает за {Short(fight.Blows)} удара, быстрее чем за {Short(Rules.LeastBlows)}";
    }

    /// <summary>Вещи, которые есть у врага, но в его модели не нарисованы.</summary>
    public IEnumerable<string> Unseen(Asset asset, Outfit outfit)
    {
        var missing = assets.Rules.MissingParts(asset.Species!.Values["model"].GetString()!);
        if (!CanWear(asset) || missing.Length == 0) return [];
        return outfit.Items.Distinct().Where(name =>
            items.Weapon(name) is { } weapon && missing.Contains($"{weapon.Form.Values["type"].GetString()} {Whole(weapon.Form, "texture")}")
            || items.Wear(name) is { } wear && missing.Contains($"{wear.Form.Slot} {wear.Form.Texture}"));
    }

    public double Goal(string role) => 100 * Roles.Losses[role];
    public static string Percent(float share) => float.IsFinite(share) ? $"{(100 * share).ToString("0", CultureInfo.InvariantCulture)}%" : "всё";
    public static string Short(double value) => Math.Round(value, 1, MidpointRounding.AwayFromZero).ToString("0.#", CultureInfo.InvariantCulture).Replace('.', ',');

    /// <summary>Записывает собранного врага в его значения: дальше сборщик работает с ним как с обычным.</summary>
    public void Write(Enemy enemy)
    {
        var (values, outfit) = (enemy.Asset.Values, enemy.Outfit);
        void Set<T>(string key, T value) => values[key] = JsonSerializer.SerializeToElement(value);
        Set("health", enemy.Body.Health);
        // Всё надетое падает с тела. Что человек уже записал в drop, второй раз не добавляем.
        var written = Outfit.Texts(values["drop"]).ToList();
        var drop = new List<string>(written);
        foreach (var item in outfit.Items) if (!written.Remove(item)) drop.Add(item);
        Set("drop", drop);
        if (outfit.Weapon.Length > 0 && CanWear(enemy.Asset)) return; // урон лежит в самом оружии
        Set("damage", new[] { enemy.Body.Low, enemy.Body.High });
        if (outfit.Weapon.Length == 0) return;
        // Оружие нарисовано в самой модели: в базу идёт готовый удар, предмет остаётся в добыче.
        Set("weapon", "");
        Set("attackCost", items.Weapon(outfit.Weapon)!.Value.Form.Values["actions"]);
        Set("attackRange", enemy.AttackRange);
    }
}
