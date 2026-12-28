using System.Text.Json;

namespace EIRebuild64.Assets;

/// <summary>Герой, для которого рассчитан враг своей ступени: ближний бой, средняя сложность, одна автоатака.</summary>
public sealed record HeroStep(decimal Tier, double Health, double Damage, double Armor, double Dodge, double Period);

/// <summary>
/// Сила врага по роли. Роль говорит, какую долю здоровья в среднем снимает враг у героя своей ступени за победный бой,
/// отсюда обратным расчётом урон. Правила удара повторяют Game/Combat/NewCombat.h при начальных ползунках F10.
/// С настоящим розыгрышем боя расчёт сверяет тест «Роль врага даёт обещанную потерю» (tests/unit/DangerTests.cpp).
/// </summary>
public sealed class EnemyRoles(IReadOnlyDictionary<string, double> losses, IReadOnlyList<HeroStep> heroes)
{
    // Меткость, уворот и скользящий удар из NewCombat::Settings.
    const double EnemyHit = 75, HitPerAttack = .6, MostHit = 95, LeastHit = 5, EnemyDodge = 5, DodgePerDefense = .6, MostDodge = 35, Glance = .5;
    const double ArmorPower = 2, CrushingArmor = .7;
    // Кинжал начинающего: меткость с нехваткой мастерства 8, крит в мягкое место.
    const double HeroAccuracy = 95, HeroCrit = 10, HeroCritPower = 25, HeroCritArmor = .5;
    // Удары по голове стоят дороже: части тела по весам RandomPart, их цена из NewCombat::Frame.
    const double PartPrice = .1 * 1.01 / .769 + .35 * 1.01 + .55;
    // Враг бежит, когда здоровья меньше 15% (DeathFearConfig в main.lua). Змеи, жабы, крабы и нежить не бегут: виды как в DF_Eligible (aiUnitLogic.cpp).
    public const double Fear = .15;
    static readonly string[] Afraid = ["Human Male", "Human Female", "Orc Male", "Orc Female", "Goblin", "GoblinAxe", "Goblin_Sling", "Boar", "BoarBl", "Rat", "TigerRed", "TigerWhite", "WolfGrey", "WolfWhite", "WolfBlack", "Dog", "Hyena", "Fox",
        "LizardmanGreen", "LizardmanBlue", "LizardmanBlack", "Leopard", "Warg"];
    // Очки действия врага: 10 + 0,2 за ловкость, на средней сложности на 15% меньше. Тиков в секунде 15.
    const double Actions = 10, ActionsPerDexterity = .2, MiddleDifficulty = .85, Ticks = 15;
    // Первый удар врага приходит от 0,2 его цикла раньше героя до 0,5 позже (FirstAnswer в Danger.h).
    const double Earliest = .2, Window = .7;

    public IReadOnlyDictionary<string, double> Losses => losses;
    /// <summary>Враг с такой ролью герою не по силам, его тело и оружие ни подо что не подгоняются.</summary>
    public bool IsBeyond(string role) => losses.TryGetValue(role, out var loss) && double.IsPositiveInfinity(loss);
    public IReadOnlyList<HeroStep> Heroes => heroes;

    static double Number(Asset asset, string key) => asset.Values[key].GetDouble();
    static double[] Shares(Asset asset, string key) => [.. asset.Species!.Values[key].EnumerateArray().Select(part => part.GetDouble())];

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

    /// <summary>Каким должен быть урон врага, в процентах от записанного у префаба.</summary>
    public double DamagePercent(Asset asset, double health)
    {
        var hero = HeroOf(Number(asset, "tier"));
        var armor = Shares(asset, "defenseShare").Select(share => share * Number(asset, "armor")).ToArray();
        var (blow, square) = Blow(hero.Damage, [1], armor, HeroAccuracy, Math.Min(MostDodge, EnemyDodge + DodgePerDefense * Number(asset, "defense")), HeroCrit, HeroCritPower, HeroCritArmor);
        (blow, square) = (blow * PartPrice, square * PartPrice * PartPrice);
        // Последний удар в среднем снимает лишнее, поэтому ударов чуть больше, чем здоровье, делённое на урон.
        var alive = IsAfraid(asset) ? 1 - Fear : 1;
        var blows = health * alive / blow + square / (2 * blow * blow);
        var period = Math.Floor(Number(asset, "attackCost") * Ticks / ((Actions + ActionsPerDexterity * Number(asset, "dexterity")) * MiddleDifficulty));
        // Бой кончается на целом ударе героя, поэтому ответы считаются для двух соседних чисел ударов.
        var (whole, rest) = (Math.Floor(blows), blows - Math.Floor(blows));
        var answers = (1 - rest) * Answers((whole - 1) * hero.Period / period) + rest * Answers(whole * hero.Period / period);
        var target = losses[asset.Values["role"].GetString()!] * hero.Health / (answers * PartPrice);

        var damage = asset.Values["damage"].EnumerateArray().Average(value => value.GetDouble());
        var shares = Shares(asset, "attackShare");
        var worn = Enumerable.Repeat(hero.Armor, Physical).ToArray();
        var accuracy = Math.Min(MostHit, EnemyHit + HitPerAttack * Number(asset, "attack"));
        double low = 0, high = 100;
        for (var i = 0; i < 40; i++)
        {
            var middle = (low + high) / 2;
            if (Blow(damage * middle, shares, worn, accuracy, hero.Dodge, Number(asset, "critChance"), Number(asset, "critPower"), 1).Mean < target) low = middle;
            else high = middle;
        }
        return 100 * low;
    }

    /// <summary>Сколько раз враг успеет ударить до победы. cycles: длина боя в его циклах.</summary>
    static double Answers(double cycles) => Enumerable.Range(0, Math.Max(0, (int)Math.Floor(cycles)) + 2).Sum(blow => Math.Clamp((cycles - blow + Earliest) / Window, 0, 1));

    const int Physical = 3, Crushing = 2;

    /// <summary>Средний урон одного удара и средний квадрат: полный удар, крит или скользящий.</summary>
    static (double Mean, double Square) Blow(double damage, double[] shares, double[] armor, double accuracy, double dodge, double crit, double critPower, double critArmor)
    {
        double Pass(double raw, double pierced) => shares.Select((share, type) =>
        {
            var hit = raw * share;
            if (hit <= 0 || type >= Physical) return hit;
            var passed = hit * hit / (hit + ArmorPower * armor[type] * pierced * (type == Crushing ? CrushingArmor : 1));
            return passed < 1 ? 0 : passed;
        }).Sum();
        var full = Math.Clamp(accuracy - dodge, LeastHit, MostHit) / 100;
        (double Chance, double Damage)[] outcomes = [(full * (1 - crit / 100), Pass(damage, 1)), (full * crit / 100, Pass(damage * (1 + critPower / 100), critArmor)), (1 - full, Pass(damage * Glance, 1))];
        return (outcomes.Sum(outcome => outcome.Chance * outcome.Damage), outcomes.Sum(outcome => outcome.Chance * outcome.Damage * outcome.Damage));
    }
}
