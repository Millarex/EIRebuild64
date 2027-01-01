namespace EIRebuild64.AssetToolbox;

/// <summary>Что человек закрепил: вещь целиком, только форма или только материал. Second ещё бывает Nothing и Pair.</summary>
public sealed record Pins(string? Weapon = null, string? Second = null, string? Wears = null)
{
    /// <summary>Вторая рука пустая.</summary>
    public const string Nothing = "-";
    /// <summary>Во второй руке то же оружие, что в первой.</summary>
    public const string Pair = "pair";
}

public sealed record Suggestion(Enemy Enemy, FightResult Fight, int Units);

/// <summary>Found: подошедшие комплекты. Closest: если не подошёл ни один, самый близкий к роли.</summary>
public sealed record Suggestions(string Source, int Tried, IReadOnlyList<Suggestion> Found, Suggestion? Closest);

/// <summary>
/// Предлагает врагу оружие, щит или пару и одежду под его роль. Сначала из вещей его фракции, потом из вещей акта. Выбирает и записывает человек.
/// Одежда берётся готовым комплектом с другого врага: по частям выходит пёстрое. Пара это два одинаковых оружия, и только той формы, что уже носят парой.
/// </summary>
public sealed class EnemyOutfitter(AssetSet assets, ItemCatalog items, EnemyLayers layers)
{
    const int Above = 4, Below = 6, Most = 3, Rough = 300;

    sealed record Pool(HashSet<(Asset Form, Asset Material)> Weapons, HashSet<string> Shields, HashSet<Asset> Pairs, IReadOnlyList<IReadOnlyList<string>> Wears);

    /// <summary>act: номер акта или null. Ответ на каждый источник, который пришлось смотреть.</summary>
    public List<Suggestions> Suggest(Asset asset, string role, double kind, int? act, Pins pins)
    {
        var result = new List<Suggestions>();
        var faction = asset.Values["faction"].GetString()!;
        if (faction.Length > 0) result.Add(Try($"вещи фракции «{faction}»", OfFaction(asset, faction)));
        if (act is { } number && (result.Count == 0 || result[0].Found.Count == 0)) result.Add(Try($"вещи акта {number}", OfAct(asset, number)));
        return result;

        Suggestions Try(string source, Pool pool)
        {
            var outfits = Outfits(asset, pool, pins).Where(outfit => Allowed(outfit, act) && !layers.Mistakes(asset, outfit, role).Any() && !layers.Unseen(asset, outfit).Any()).ToArray();
            // Грубо считаем всех, точно только тех, кто близок к роли.
            Suggestion Fight(Outfit outfit, int fights)
            {
                var enemy = layers.Assemble(asset, outfit, role, kind);
                return new(enemy, AssetToolbox.Fight.Run(enemy.Hero, enemy.Body, fights), Units(outfit));
            }
            var close = outfits.AsParallel().AsOrdered().Select(outfit => Fight(outfit, Rough)).OrderBy(Miss).Take(200).ToArray();
            var exact = close.AsParallel().AsOrdered().Select(each => Fight(each.Enemy.Outfit, 6000)).OrderBy(Miss).ToArray();
            var found = Different(exact.Where(each => !layers.Doubts(each.Enemy, each.Fight).Any()).ToArray());
            return new(source, outfits.Length, found, found.Count == 0 ? exact.FirstOrDefault() : null);
        }
        double Miss(Suggestion each) => Math.Abs(100 * each.Fight.Loss - layers.Goal(role));
    }

    /// <summary>Три разных: сначала разные формы оружия, потом хотя бы материал, потом щит или одежда.</summary>
    static List<Suggestion> Different(Suggestion[] sorted)
    {
        var result = new List<Suggestion>();
        Func<Outfit, object>[] looks = [outfit => outfit.Weapon.Split('.')[0], outfit => outfit.Weapon, outfit => outfit];
        foreach (var look in looks)
            foreach (var each in sorted)
                if (result.Count < Most && result.All(other => !look(other.Enemy.Outfit).Equals(look(each.Enemy.Outfit)))) result.Add(each);
        return result;
    }

    // Проверяем и фракционные комплекты, и явно закреплённые вещи до расчёта боя.
    bool Allowed(Outfit outfit, int? act)
    {
        bool FitsAct(int number)
        {
            bool Hand(string name) => items.Weapon(name) is { } item && Marked(item.Form, number) && Marked(item.Material, number);
            return Hand(outfit.Weapon) && (outfit.Second.Length == 0 || Hand(outfit.Second))
                && outfit.Wears.All(name => items.Wear(name) is { } item && Marked(item.Form.Blueprint, number) && Marked(item.Material, number));
        }
        return act is { } number ? FitsAct(number) : Enumerable.Range(1, Property.LastAct).Any(FitsAct);
    }

    static bool Marked(Asset item, int act) => !item.Values["special"].GetBoolean()
        && item.Values["acts"].EnumerateArray().Any(value => value.GetInt32() == act);

    IEnumerable<Asset> Neighbours(Asset asset)
    {
        var tier = asset.Values["tier"].GetInt32();
        return assets["prefabs"].Where(other => EnemyLayers.CanWear(other) && other.Values["tier"].GetInt32() is var level && level >= tier - Below && level <= tier + Above);
    }

    Pool OfFaction(Asset asset, string faction)
    {
        var near = Neighbours(asset).Where(other => other.Values["faction"].GetString() == faction).Select(Outfit.Of).ToArray();
        var worn = near.Select(outfit => items.Weapon(outfit.Weapon)).OfType<(Asset Form, Asset Material)>().ToArray();
        return new([.. Pairs(worn.Select(item => item.Form).Distinct(), [.. worn.Select(item => item.Material).Distinct()])], Shields(near), InPairs(near), Sets(near));
    }

    Pool OfAct(Asset asset, int act)
    {
        bool Available(Asset item) => Marked(item, act);
        var near = Neighbours(asset).Select(Outfit.Of).ToArray();
        var materials = assets["materials"].Where(Available).ToArray();
        var forms = assets["weapons"].Where(Available).ToArray();
        return new([.. Pairs(forms, materials)],
            [.. Shields(near).Where(name => items.Weapon(name) is var (form, material) && Available(form) && Available(material))],
            [.. InPairs(near).Where(Available)],

            [.. Sets(near).Where(set => set.All(name => items.Wear(name) is { } item && Available(item.Form.Blueprint) && Available(item.Material)))]);
    }

    static IEnumerable<(Asset Form, Asset Material)> Pairs(IEnumerable<Asset> forms, Asset[] materials) =>
        from form in forms from material in materials where Fits(form, material) select (form, material);

    static bool Fits(Asset form, Asset material) =>
        form.Values["materialType"].GetString() == material.Values["type"].GetString() && (EnemyLayers.IsShield(form) || material.Values["damage"].GetDouble() > 0);

    HashSet<string> Shields(IEnumerable<Outfit> outfits) =>
        [.. outfits.Where(outfit => items.Weapon(outfit.Second) is { } item && EnemyLayers.IsShield(item.Form)).Select(outfit => ItemCatalog.WithoutSpells(outfit.Second))];

    HashSet<Asset> InPairs(IEnumerable<Outfit> outfits) =>
        [.. outfits.Select(outfit => (Right: items.Weapon(outfit.Weapon)?.Form, Left: items.Weapon(outfit.Second)?.Form)).Where(hands => hands.Right is not null && hands.Right == hands.Left).Select(hands => hands.Right!)];

    static List<IReadOnlyList<string>> Sets(IEnumerable<Outfit> outfits) =>
        [.. outfits.Where(outfit => outfit.Wears.Count > 0).Select(outfit => outfit.Wears.Select(ItemCatalog.WithoutSpells).ToArray()).DistinctBy(set => string.Join('|', set.Order(StringComparer.Ordinal)))];

    IEnumerable<Outfit> Outfits(Asset asset, Pool pool, Pins pins)
    {
        var weapons = Weapons(asset, pool, pins.Weapon).ToArray();
        var shields = pins.Second switch
        {
            null => pool.Shields.Prepend("").ToArray(),
            Pins.Nothing => [""],
            Pins.Pair => [],
            var pin when items.Weapon(pin) is not null => [pin],
            var pin => pool.Shields.Where(name => Matches(name, pin)).ToArray(),
        };
        var sets = pool.Wears.Where(set => pins.Wears is null || set.All(name => Matches(name, pins.Wears))).ToArray();
        return from weapon in weapons
               let name = $"{weapon.Form.RowName}.{weapon.Material.RowName}"
               from second in PairFits(weapon) ? shields.Append(name) : shields
               where second.Length == 0 || !EnemyLayers.IsTwoHanded(weapon.Form)
               from set in sets
               select new Outfit(name, second, set);

        // Пару, которую назвал человек, проверяем только на две руки.
        bool PairFits((Asset Form, Asset Material) weapon) => pins.Second == Pins.Pair
            || pins.Second is null && pool.Pairs.Contains(weapon.Form) && EnemyLayers.Mastery(weapon.Form, weapon.Material, pair: true) <= asset.Values["perkMelee"].GetSingle();
    }

    /// <summary>Оружие по мастерству врага. Если не по силам ничего, берём самое простое.</summary>
    IEnumerable<(Asset Form, Asset Material)> Weapons(Asset asset, Pool pool, string? pin)
    {
        if (pin is not null && items.Weapon(pin) is { } whole) return [whole];
        var melee = pool.Weapons.Where(item => EnemyLayers.IsMelee(item.Form)).ToArray();
        if (pin is not null)
        {
            // Закреплённая форма берётся, даже если у соседей её нет.
            var form = assets["weapons"].FirstOrDefault(item => item.RowName.Equals(pin, StringComparison.OrdinalIgnoreCase));
            melee = form is not null ? [.. Pairs([form], [.. pool.Weapons.Select(item => item.Material).Distinct()])] : [.. melee.Where(item => item.Material.RowName.Equals(pin, StringComparison.OrdinalIgnoreCase))];
        }
        if (melee.Length == 0) return [];
        var limit = Math.Max(asset.Values["perkMelee"].GetSingle(), melee.Min(item => EnemyLayers.Mastery(item.Form, item.Material)));
        return melee.Where(item => EnemyLayers.Mastery(item.Form, item.Material) <= limit);
    }

    static bool Matches(string name, string pin) => name.Equals(pin, StringComparison.OrdinalIgnoreCase) || name.Split('.', 2).Contains(pin, StringComparer.OrdinalIgnoreCase);

    /// <summary>Сколько единиц материала надето.</summary>
    public int Units(Outfit outfit) =>
        new[] { outfit.Weapon, outfit.Second }.Sum(name => items.Weapon(name)?.Form.Values["components"].GetInt32() ?? 0) + outfit.Wears.Sum(name => items.Wear(name)?.Form.Components ?? 0);
}
