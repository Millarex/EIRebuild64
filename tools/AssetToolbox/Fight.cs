namespace EIRebuild64.AssetToolbox;

/// <summary>Боец для розыгрыша. Части тела: голова, корпус, левая и правая рука, левая и правая нога. Типы урона как в attackShare.</summary>
public sealed record Fighter
{
    public const int Parts = 6, Types = 7;

    public float Health { get; init; }
    /// <summary>Тиков на удар, в секунде их 15.</summary>
    public float Period { get; init; } = 1;
    /// <summary>Ниже этой доли здоровья бежит и больше не бьёт.</summary>
    public float Fear { get; init; }
    public float Accuracy { get; init; } = 100;
    public float Low { get; init; }
    public float High { get; init; }
    public float[] Share { get; init; } = new float[Types];
    public float CritChance { get; init; }
    /// <summary>Собственная сила крита, меньше нуля: по типу урона.</summary>
    public float CritPower { get; init; } = -1;
    public float Dodge { get; init; }
    public float Parry { get; init; }
    public float BlockChance { get; init; }
    public float Block { get; init; }
    public float[,] Armor { get; init; } = new float[Parts, Types];
    /// <summary>Пара: удар левой руки, бьёт через раз. Берутся только урон, тип и крит, остальное у бойца одно.</summary>
    public Fighter? Left { get; init; }
}

/// <summary>Чем кончается бой один на один. Loss: сколько здоровья стоит победа, 1 это всё здоровье. Blows: за сколько ударов героя умирает враг.</summary>
public sealed record FightResult(float Loss, float Blows, float Wins);

/// <summary>
/// Розыгрыш боя по правилам Game/Combat/NewCombat.h и Danger.h при начальных ползунках F10: автоатака, без хитростей и заклинаний.
/// Правила здесь повторены, потому что сборщик не видит кода игры. Чтобы они не разошлись, обе стороны считают бои из tests/unit/fights.inc:
/// тест «Розыгрыш сборщика совпадает с игрой» в DangerTests.cpp и FightMatchesTheGame в тестах сборщика.
/// </summary>
public static class Fight
{
    const float LeastHit = 5, MostHit = 95, Glance = .5f, ArmorPower = 2, CrushingArmor = 70, PiercingArmor = 50, PiercingCrit = 25, Crit = 50;
    const int Piercing = 0, Crushing = 2, Physical = 3, Body = 1, Longest = 400;
    static readonly float[] Share = [.769f, 1, .7f, .7f, .85f, .85f], Vitality = [1.01f, 1.01f, .7f, .7f, .85f, .85f];
    // Голова 10%, корпус 35%, руки по 10%, левая нога 20%, правая 15%.
    static readonly int[] RandomPart = [0, 0, 1, 1, 1, 1, 1, 1, 1, 2, 2, 3, 3, 4, 4, 4, 4, 5, 5, 5];

    sealed class Dice
    {
        uint state = 2463534242u;
        public float Roll()
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (state >> 8) * (100f / 16777216f);
        }
    }

    sealed class Wounds
    {
        readonly float health;
        readonly float[] whole = new float[Fighter.Parts], left = new float[Fighter.Parts];
        public Wounds(float health)
        {
            this.health = health;
            for (var i = 0; i < Fighter.Parts; i++) left[i] = whole[i] = Share[i] * health;
        }
        public void Hit(int part, float damage) => left[left[part] > 0 ? part : Body] -= damage;
        public float Left()
        {
            float result = 1;
            for (var i = 0; i < Fighter.Parts; i++) result -= (1 - Math.Max(0, left[i]) / whole[i]) * Vitality[i];
            return result;
        }
        public bool Beaten(float fear) => Left() is var rest && (rest * health < .5f || rest < fear);
    }

    /// <summary>fights: чем больше, тем точнее. 6000 дают ошибку меньше пункта.</summary>
    public static FightResult Run(Fighter hero, Fighter enemy, int fights = 6000)
    {
        var (loss, blows, endless) = Price(hero, enemy, fights);
        return new(loss, blows, endless ? 0 : Wins(hero, enemy, fights));
    }

    /// <summary>Цена победы. Смерть героя бой не обрывает, иначе у опасных врагов цена выглядела бы меньше.</summary>
    static (float Loss, float Blows, bool Endless) Price(Fighter hero, Fighter enemy, int fights)
    {
        var dice = new Dice();
        double sum = 0;
        long blows = 0;
        for (var fight = 0; fight < fights; fight++)
        {
            var other = new Wounds(enemy.Health);
            float heroNext = 0, enemyNext = FirstAnswer(enemy.Period, dice), lost = 0;
            var hand = 0;
            for (var count = 0; !other.Beaten(enemy.Fear);)
            {
                if (heroNext <= enemyNext)
                {
                    if (++count > Longest) return (float.PositiveInfinity, float.PositiveInfinity, true);
                    var (part, damage) = Blow(hero, enemy, dice);
                    other.Hit(part, damage);
                    heroNext += hero.Period;
                    blows++;
                }
                else
                {
                    var (part, damage) = Blow(Hand(enemy, hand++), hero, dice);
                    lost += damage * Vitality[part] / (Share[part] * hero.Health);
                    enemyNext += enemy.Period;
                }
            }
            sum += lost;
        }
        return ((float)(sum / fights), (float)blows / fights, false);
    }

    static float Wins(Fighter hero, Fighter enemy, int fights)
    {
        var dice = new Dice();
        var wins = 0;
        for (var fight = 0; fight < fights; fight++)
        {
            Wounds own = new(hero.Health), other = new(enemy.Health);
            float heroNext = 0, enemyNext = FirstAnswer(enemy.Period, dice);
            var hand = 0;
            while (!own.Beaten(0) && !other.Beaten(enemy.Fear))
            {
                if (heroNext <= enemyNext)
                {
                    var (part, damage) = Blow(hero, enemy, dice);
                    other.Hit(part, damage);
                    heroNext += hero.Period;
                }
                else
                {
                    var (part, damage) = Blow(Hand(enemy, hand++), hero, dice);
                    own.Hit(part, damage);
                    enemyNext += enemy.Period;
                }
            }
            if (!own.Beaten(0)) wins++;
        }
        return (float)wins / fights;
    }

    // Первый удар врага приходит от 0,2 его цикла раньше героя до 0,5 позже.
    static float FirstAnswer(float period, Dice dice) => (-.2f + .7f * dice.Roll() * .01f) * period;

    static Fighter Hand(Fighter enemy, int blow) => blow % 2 == 1 && enemy.Left is { } left ? left : enemy;

    static (int Part, float Damage) Blow(Fighter from, Fighter to, Dice dice)
    {
        var part = RandomPart[(int)(dice.Roll() * .2f) % 20];
        float critRoll = dice.Roll(), strength = dice.Roll() * .01f;
        var glanced = dice.Roll() >= Math.Clamp(from.Accuracy - to.Dodge, LeastHit, MostHit);
        if (glanced) part = Body; // скользящий удар соскальзывает в корпус: NewCombat::LandingPart
        var crit = !glanced && critRoll < from.CritChance;
        var main = Array.IndexOf(from.Share, from.Share.Max());
        var multiplier = 1 + (!crit ? 0 : from.CritPower >= 0 ? from.CritPower : main == Piercing ? PiercingCrit : Crit) * .01f;
        var raw = (from.Low + (from.High - from.Low) * strength) * multiplier * (glanced ? Glance : 1);
        if (dice.Roll() < to.Parry) return (part, 0);
        var block = dice.Roll() < to.BlockChance ? to.Block : 0;
        float total = 0;
        for (var type = 0; type < Fighter.Types; type++)
        {
            var hit = raw * from.Share[type];
            if (hit <= 0) continue;
            total += type < Physical ? Pass(hit - block, to.Armor[part, type], type, crit && from.CritPower < 0) : Math.Max(0, hit - block * .5f - Math.Max(0, to.Armor[part, type]));
        }
        return (part, total);
    }

    static float Pass(float hit, float armor, int type, bool pierces)
    {
        if (hit <= 0) return 0;
        armor = Math.Max(0, armor);
        if (type == Crushing) armor *= CrushingArmor * .01f;
        if (type == Piercing && pierces) armor *= 1 - PiercingArmor * .01f;
        var damage = hit * hit / (hit + ArmorPower * armor);
        return damage < 1 ? 0 : damage;
    }
}
