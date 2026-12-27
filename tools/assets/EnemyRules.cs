using System.Text.Json;

namespace EIRebuild64.Assets;

/// <summary>
/// Общие числа врагов из Assets/rules/enemies.json. Здоровье: число префаба × общее правило × вид × личная поправка.
/// Урон: у врага с ролью его выводит EnemyRoles, у остальных это число мода × общий процент × вид; сверху личная поправка.
/// </summary>
public sealed record EnemyRules(decimal HealthPercent, decimal HealthPerAttack, decimal HealthLimit, decimal DamagePercent, IReadOnlyList<(int FromTier, int Units)> LootNorm, EnemyRoles Roles)
{
    /// <summary>Множитель действует, только если у врага включены общие правила: битые задания живут с числами мода.</summary>
    static bool Common(Asset asset) => asset.Values["commonRules"].GetBoolean();
    static decimal Number(Asset asset, string key) => asset.Values[key].GetDecimal();

    /// <summary>Атака врага. У людей и орков своё поле пустое, их атаку мод берёт из навыка владения оружием.</summary>
    public static decimal Attack(Asset asset) => Number(asset, "attack") is > 0 and var own ? own : Math.Max(Number(asset, "perkMelee"), Number(asset, "perkArchery"));

    public float Health(Asset asset)
    {
        var health = Number(asset, "health");
        if (!Common(asset)) return (float)health;
        var rule = Math.Min(HealthLimit, HealthPercent + HealthPerAttack * Attack(asset));
        return (float)Math.Round(health * rule * Number(asset, "kindHealth") * Number(asset, "ownHealth") / 1_000_000m, MidpointRounding.AwayFromZero);
    }

    /// <summary>Урон в процентах от записанного. Его применяет движок: у врагов с оружием урон лежит в самом оружии, а оно общее с героем.</summary>
    public decimal Damage(Asset asset)
    {
        if (!Common(asset)) return 100;
        var common = Role(asset).Length > 0 ? (decimal)Roles.DamagePercent(asset, Health(asset)) : DamagePercent * Number(asset, "kindDamage") / 100;
        return common * Number(asset, "ownDamage") / 100;
    }

    public static string Role(Asset asset) => asset.Values["role"].GetString()!;

    public int NormOf(int tier) => LootNorm.Last(step => step.FromTier <= tier).Units;
}

public sealed partial class AssetSet
{
    public EnemyRules Rules { get; private set; } = new(100, 0, 100, 100, [(0, 0)], new(new Dictionary<string, double>(), []));

    void LoadRules()
    {
        const string file = "rules/enemies.json";
        if (Open(Path.Combine(root, "rules", "enemies.json")) is not { } document) return;
        CheckKeys(document, file, "$schema", "note", "health", "damage", "lootNorm", "roles", "heroes");
        var health = Numbers(Section(document, "health") ?? default, $"{file}, health", "percent", "perAttack", "limit");
        var damage = Numbers(Section(document, "damage") ?? default, $"{file}, damage", "percent");
        var roles = new Dictionary<string, double>();
        foreach (var role in Items(document, "roles"))
        {
            CheckKeys(role, $"{file}, roles", "key", "name", "loss");
            if (Text(role, "key") is not { Length: > 0 } key || !role.TryGetProperty("loss", out var loss) || loss.ValueKind != JsonValueKind.Number || loss.GetDouble() is <= 0 or > 200 || !roles.TryAdd(key, loss.GetDouble() / 100))
                problems.Error(file, "roles: у каждой роли свой key и loss от 1 до 200, процент здоровья героя");
        }
        var heroes = Items(document, "heroes").Select(step => Numbers(step, $"{file}, heroes", "tier", "health", "damage", "armor", "dodge", "period"))
            .Select(step => new HeroStep(step[0], (double)step[1], (double)step[2], (double)step[3], (double)step[4], (double)step[5])).ToArray();
        if (heroes.Length == 0 || !heroes.Zip(heroes.Skip(1)).All(pair => pair.First.Tier < pair.Second.Tier)) problems.Error(file, "heroes: нужна хотя бы одна ступень, ступени tier по возрастанию");
        var steps = Items(document, "lootNorm").Select(step => Numbers(step, $"{file}, lootNorm", "fromTier", "units")).Select(step => ((int)step[0], (int)step[1])).ToArray();
        if (steps.Length == 0 || steps[0].Item1 != 0 || !steps.Zip(steps.Skip(1)).All(pair => pair.First.Item1 < pair.Second.Item1))
            problems.Error(file, "lootNorm: первая ступень fromTier должна быть 0, следующие идут по возрастанию");
        else Rules = new(health[0], health[1], health[2], damage[0], steps, new(roles, heroes));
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
