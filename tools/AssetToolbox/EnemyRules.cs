using System.Text.Json;

namespace EIRebuild64.AssetToolbox;

/// <summary>
/// Общие числа врагов из Assets/rules/enemies.json. Враг без health собран из слоёв (EnemyLayers): его числа уже готовы, эти правила его не касаются.
/// Остальные ждут своей очереди. Здоровье: число префаба × общее правило × вид × личная поправка, урон: число мода × общий процент × вид × личная поправка.
/// Сверху у всех ждущих раздел waiting: он возвращает бою то, что раньше давала герою нормальная сложность.
/// </summary>
public sealed record EnemyRules(decimal HealthPercent, decimal HealthPerAttack, decimal HealthLimit, decimal DamagePercent, decimal WaitingHealth, decimal WaitingDamage, IReadOnlyList<(int FromTier, int Units)> LootNorm, EnemyRoles Roles, LayerRules Layers,
    IReadOnlyList<string> Factions, IReadOnlyDictionary<string, string[]> Models)
{
    /// <summary>Каких деталей снаряжения нет у модели: место или класс оружия и номер.</summary>
    public string[] MissingParts(string model) => Models.GetValueOrDefault(model, []);

    /// <summary>Множитель действует, только если у врага включены общие правила: битые задания живут с числами мода.</summary>
    static bool Common(Asset asset) => asset.Values["commonRules"].GetBoolean();
    static decimal Number(Asset asset, string key) => asset.Values[key].GetDecimal();

    /// <summary>Атака врага. У людей и орков своё поле пустое, их атаку мод берёт из навыка владения оружием.</summary>
    public static decimal Attack(Asset asset) => Number(asset, "attack") is > 0 and var own ? own : Math.Max(Number(asset, "perkMelee"), Number(asset, "perkArchery"));

    public float Health(Asset asset)
    {
        var health = Number(asset, "health");
        if (asset.Layered || health <= 0) return (float)health;
        if (Common(asset)) health = health * Math.Min(HealthLimit, HealthPercent + HealthPerAttack * Attack(asset)) * Number(asset, "kindHealth") * Number(asset, "ownHealth") / 1_000_000m;
        return (float)Math.Max(1, Math.Round(health * WaitingHealth / 100, MidpointRounding.AwayFromZero));
    }

    /// <summary>Урон в процентах от записанного. Его применяет движок: у врагов с оружием урон лежит в самом оружии, а оно общее с героем.</summary>
    public decimal Damage(Asset asset)
    {
        if (asset.Layered) return 100;
        return WaitingDamage * (Common(asset) ? DamagePercent * Number(asset, "kindDamage") * Number(asset, "ownDamage") / 1_000_000m : 1);
    }

    public static string Role(Asset asset) => asset.Values["role"].GetString()!;

    public int NormOf(int tier) => LootNorm.Last(step => step.FromTier <= tier).Units;
}

public sealed partial class AssetSet
{
    public EnemyRules Rules { get; private set; } = new(100, 0, 100, 100, 100, 100, [(0, 0)], new(new Dictionary<string, double>(), []), new(0, 0, 0, 0), [], new Dictionary<string, string[]>());

    void LoadRules()
    {
        const string file = "rules/enemies.json";
        if (Open(Path.Combine(root, "rules", "enemies.json")) is not { } document) return;
        CheckKeys(document, file, "$schema", "note", "health", "damage", "waiting", "lootNorm", "roles", "heroes", "layers", "factions", "models");
        var health = Numbers(Section(document, "health") ?? default, $"{file}, health", "percent", "perAttack", "limit");
        var damage = Numbers(Section(document, "damage") ?? default, $"{file}, damage", "percent");
        var waiting = Numbers(Section(document, "waiting") ?? default, $"{file}, waiting", "health", "damage");
        var roles = new Dictionary<string, double>();
        foreach (var role in Items(document, "roles"))
        {
            CheckKeys(role, $"{file}, roles", "key", "name", "loss");
            // Роль без loss: враг не по силам, подгонять его не под что.
            double? share = !role.TryGetProperty("loss", out var loss) ? double.PositiveInfinity : loss.ValueKind == JsonValueKind.Number && loss.GetDouble() is > 0 and <= 200 ? loss.GetDouble() / 100 : null;
            if (Text(role, "key") is not { Length: > 0 } key || share is null || !roles.TryAdd(key, share.Value))
                problems.Error(file, "roles: у каждой роли свой key и loss от 1 до 200, процент здоровья героя. Без loss враг не по силам");
        }
        var heroes = Items(document, "heroes").Select(step => Numbers(step, $"{file}, heroes", "tier", "health", "damage", "armor", "dodge", "period"))
            .Select(step => new HeroStep(step[0], (double)step[1], (double)step[2], (double)step[3], (double)step[4], (double)step[5])).ToArray();
        if (heroes.Length == 0 || !heroes.Zip(heroes.Skip(1)).All(pair => pair.First.Tier < pair.Second.Tier)) problems.Error(file, "heroes: нужна хотя бы одна ступень, ступени tier по возрастанию");
        var layers = Numbers(Section(document, "layers") ?? default, $"{file}, layers", "health", "fist", "tolerance", "leastBlows").Select(value => (double)value).ToArray();
        var factions = new List<string>();
        foreach (var faction in Items(document, "factions"))
        {
            CheckKeys(faction, $"{file}, factions", "name", "note");
            if (Text(faction, "name") is not { Length: > 0 } name || factions.Contains(name)) problems.Error(file, "factions: у каждой фракции своё имя name");
            else factions.Add(name);
        }
        var models = new Dictionary<string, string[]>();
        foreach (var model in Items(document, "models"))
        {
            var missing = Section(model, "missing") is { ValueKind: JsonValueKind.Array } list && list.EnumerateArray().All(part => part.ValueKind == JsonValueKind.String) ? Outfit.Texts(list) : null;
            if (Text(model, "model") is not { Length: > 0 } name || missing is null || !models.TryAdd(name, missing)) problems.Error(file, "models: нужны имя модели model и список деталей missing, модель не повторяется");
        }
        var steps = Items(document, "lootNorm").Select(step => Numbers(step, $"{file}, lootNorm", "fromTier", "units")).Select(step => ((int)step[0], (int)step[1])).ToArray();
        if (steps.Length == 0 || steps[0].Item1 != 0 || !steps.Zip(steps.Skip(1)).All(pair => pair.First.Item1 < pair.Second.Item1))
            problems.Error(file, "lootNorm: первая ступень fromTier должна быть 0, следующие идут по возрастанию");
        else Rules = new(health[0], health[1], health[2], damage[0], waiting[0], waiting[1], steps, new(roles, heroes), new(layers[0], layers[1], layers[2], layers[3]), factions, models);
    }

    /// <summary>Объект, в котором есть все эти числа и ничего больше.</summary>
    decimal[] Numbers(JsonElement item, string where, params string[] keys)
    {
        if (item.ValueKind != JsonValueKind.Object) { problems.Error(where, "нет такого раздела"); return new decimal[keys.Length]; }
        foreach (var field in item.EnumerateObject().Where(field => !keys.Contains(field.Name))) problems.Error(where, $"ключа {field.Name} здесь быть не может. Возможны: {string.Join(", ", keys)}");
        return [.. keys.Select(key =>
        {
            if (item.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.Number && value.TryGetDecimal(out var number) && number >= 0) return number;
            problems.Error(where, $"{key}: нужно число не меньше нуля");
            return 0;
        })];
    }
}
