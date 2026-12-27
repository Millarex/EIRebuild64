using System.Text.Json;

namespace EIRebuild64.Assets;

/// <summary>
/// Общие числа врагов из Assets/rules/enemies.json. Число префаба, общее правило, вид и личная поправка перемножаются,
/// поэтому сложность всех врагов, одного вида или одного врага меняется в одном месте.
/// </summary>
public sealed record EnemyRules(decimal HealthPercent, decimal HealthPerAttack, decimal HealthLimit, decimal DamagePercent, IReadOnlyList<(int FromTier, int Units)> LootNorm, decimal EqualFightWins)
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
    public decimal Damage(Asset asset) => Common(asset) ? DamagePercent * Number(asset, "kindDamage") * Number(asset, "ownDamage") / 10_000m : 100;

    public int NormOf(int tier) => LootNorm.Last(step => step.FromTier <= tier).Units;
}

public sealed partial class AssetSet
{
    public EnemyRules Rules { get; private set; } = new(100, 0, 100, 100, [(0, 0)], 50);

    void LoadRules()
    {
        const string file = "rules/enemies.json";
        if (Open(Path.Combine(root, "rules", "enemies.json")) is not { } document) return;
        CheckKeys(document, file, "$schema", "note", "health", "damage", "lootNorm", "equalFight");
        var health = Numbers(Section(document, "health") ?? default, $"{file}, health", "percent", "perAttack", "limit");
        var damage = Numbers(Section(document, "damage") ?? default, $"{file}, damage", "percent");
        // В базы игры цель не идёт: по ней тест боя проверяет силу равного врага и подсказывает его ownDamage.
        var equal = Numbers(Section(document, "equalFight") ?? default, $"{file}, equalFight", "wins");
        if (equal[0] is < 5 or > 95) problems.Error(file, "equalFight, wins: процент побед от 5 до 95");
        var steps = Items(document, "lootNorm").Select(step => Numbers(step, $"{file}, lootNorm", "fromTier", "units")).Select(step => ((int)step[0], (int)step[1])).ToArray();
        if (steps.Length == 0 || steps[0].Item1 != 0 || !steps.Zip(steps.Skip(1)).All(pair => pair.First.Item1 < pair.Second.Item1))
            problems.Error(file, "lootNorm: первая ступень fromTier должна быть 0, следующие идут по возрастанию");
        else Rules = new(health[0], health[1], health[2], damage[0], steps, equal[0]);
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
