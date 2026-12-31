using System.Text.Json;

namespace EIRebuild64.AssetToolbox;

/// <summary>Герой, с которым сравнивают врага своей ступени: ближний бой, нормальная сложность, одна автоатака. Урон средний, с материалом и силой.</summary>
public sealed record HeroStep(decimal Tier, double Health, double Damage, double Armor, double Dodge, double Period);

/// <summary>
/// Роль говорит, какую долю здоровья в среднем снимает враг у героя своей ступени за победный бой. Сам бой разыгрывает Fight.
/// </summary>
public sealed class EnemyRoles(IReadOnlyDictionary<string, double> losses, IReadOnlyList<HeroStep> heroes)
{
    // Враг бежит, когда здоровья меньше 15% (DeathFearConfig в main.lua). Змеи, жабы, крабы и нежить не бегут: виды как в DF_Eligible (aiUnitLogic.cpp).
    public const double Fear = .15;
    static readonly string[] Afraid = ["Human Male", "Human Female", "Orc Male", "Orc Female", "Goblin", "GoblinAxe", "Goblin_Sling", "Boar", "BoarBl", "Rat", "TigerRed", "TigerWhite", "WolfGrey", "WolfWhite", "WolfBlack", "Dog", "Hyena", "Fox",
        "LizardmanGreen", "LizardmanBlue", "LizardmanBlack", "Leopard", "Warg"];

    public IReadOnlyDictionary<string, double> Losses => losses;
    /// <summary>Враг с такой ролью герою не по силам, его тело и оружие ни подо что не подгоняются.</summary>
    public bool IsBeyond(string role) => losses.TryGetValue(role, out var loss) && double.IsPositiveInfinity(loss);
    public IReadOnlyList<HeroStep> Heroes => heroes;

    public static bool IsAfraid(Asset asset) => !asset.Values["noDeathFear"].GetBoolean() && Afraid.Contains(asset.Species!.RowName, StringComparer.OrdinalIgnoreCase);

    public HeroStep HeroOf(double tier)
    {
        var next = heroes.FirstOrDefault(step => (double)step.Tier >= tier) ?? heroes[^1];
        var last = heroes.LastOrDefault(step => (double)step.Tier <= tier) ?? heroes[0];
        if (next == last) return next;
        var share = (tier - (double)last.Tier) / (double)(next.Tier - last.Tier);
        double Between(Func<HeroStep, double> value) => value(last) + (value(next) - value(last)) * share;
        return new((decimal)tier, Between(step => step.Health), Between(step => step.Damage), Between(step => step.Armor), Between(step => step.Dodge), Between(step => step.Period));
    }
}
