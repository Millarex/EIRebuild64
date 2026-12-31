using System.Globalization;
using System.Text;
using System.Text.Json;

namespace EIRebuild64.AssetToolbox;

/// <summary>Команды enemy и suggest: печатают врага и вещи для него, в Assets ничего не пишут.</summary>
public sealed class EnemyCommands(AssetSet assets, AuthorFiles author)
{
    public const string Usage = """
          enemy враг         карточка врага, собранного из слоёв: здоровье, удар, цена боя
              --role роль        проверить с этой ролью: weak, equal, seasoned, strong, beyond (не по силам)
              --kind процент     поправка здоровья вида
          suggest враг       предложить до трёх комплектов вещей под роль, те же ключи и ещё:
              --act номер        если во фракции ничего не подошло, взять вещи этого акта
              --weapon, --second, --wears  закрепить вещь, форму или материал. --second - значит пустая вторая рука, --second pair пара
              Враг это имя мода, подпись или GUID, с пробелами в кавычках.
        """;
    static readonly string[] CardKeys = ["--role", "--kind"], SuggestKeys = [.. CardKeys, "--act", "--weapon", "--second", "--wears"];

    readonly ItemCatalog items = new(assets, author.Items);
    static string Text(Asset asset, string key) => asset.Values[key].GetString()!;

    public string Run(string command, IReadOnlyList<string> arguments)
    {
        var allowed = command == "suggest" ? SuggestKeys : CardKeys;
        if (arguments.Count == 0) throw new AssetException("Какой враг? Например: enemy HROrcMaleF5");
        var keys = new Dictionary<string, string>();
        for (var i = 1; i < arguments.Count; i += 2)
        {
            if (!allowed.Contains(arguments[i])) throw new AssetException($"Ключа {arguments[i]} у команды {command} нет. Есть: {string.Join(", ", allowed)}");
            if (i + 1 >= arguments.Count) throw new AssetException($"После {arguments[i]} нужно значение");
            if (!keys.TryAdd(arguments[i], arguments[i + 1])) throw new AssetException($"{arguments[i]} указан дважды");
        }

        var asset = Find(arguments[0]);
        var layers = new EnemyLayers(assets, items);
        var role = keys.GetValueOrDefault("--role", Text(asset, "role"));
        if (role.Length > 0 && !assets.Rules.Roles.Losses.ContainsKey(role)) throw new AssetException($"Роли {role} нет. Есть: {string.Join(", ", assets.Rules.Roles.Losses.Keys)}");
        // У врага, который ещё не собран из слоёв, kindHealth это поправка прежних правил, здесь она не годится.
        var kind = keys.TryGetValue("--kind", out var text) ? Percent(text) : asset.Layered ? asset.Values["kindHealth"].GetDouble() : 100;

        var output = new StringBuilder();
        if (!asset.Layered)
            output.AppendLine($"В игре этот враг считается по-старому, здоровье {assets.Rules.Health(asset):0}. Ниже он же, если собрать его из слоёв{(keys.ContainsKey("--kind") ? "" : ", поправка вида 100%")}.").AppendLine();
        if (command == "enemy") Card(output, layers, asset, role, kind);
        else Suggest(output, layers, asset, role, kind, keys);
        return output.ToString();
    }

    void Card(StringBuilder output, EnemyLayers layers, Asset asset, string role, double kind)
    {
        var outfit = Outfit.Of(asset);
        var late = LateMaterial(asset) is var (material, act) ? $"по материалу это враг {act} акта: {material.Name.ToLowerInvariant()}" : null;
        var mistakes = layers.Mistakes(asset, outfit, role.Length > 0 ? role : assets.Rules.Roles.Losses.Keys.First()).ToArray();
        // Кого не собрать, про того тоже полезно знать, для какого он акта.
        Check(mistakes.Length > 0 && late is not null ? [.. mistakes, late] : mistakes, asset);
        var enemy = layers.Assemble(asset, outfit, role, kind);
        var fight = Fight.Run(enemy.Hero, enemy.Body);
        output.AppendLine(Title(enemy, layers));
        output.AppendLine($"  в руках: {Hands(outfit)}; на теле: {Clothes(outfit)}");
        output.AppendLine($"  здоровье {enemy.Body.Health:0}, {Blow(enemy)}, раз в {EnemyLayers.Short(enemy.Body.Period / 15)} с");
        output.AppendLine($"  защита (колющий/рубящий/дробящий): {Armor(enemy.Body)}");
        output.AppendLine("  " + Price(fight));
        // Роль считается по одному удару, обычно колющему. Камень, пластины и кость держат его иначе, чем меч и молот, поэтому показываем и остальные.
        var usual = asset.Values["heroBlow"].GetInt32();
        var others = new[] { 0, 1, 2 }.Where(type => type != usual).Select(type => $"{Types[type][..^2]}им {EnemyLayers.Percent(Fight.Run(With(enemy.Hero, type), enemy.Body).Loss)}");
        output.AppendLine($"  роль считается по {Types[usual][..^2]}ему удару; если герой бьёт иначе: {string.Join(", ", others)}");
        output.AppendLine($"  опасность {Danger(fight)}");
        if (late is not null) output.AppendLine($"  {late}");
        if (enemy.Notes.Count > 0) output.AppendLine($"  посчитан не весь бой: {string.Join("; ", enemy.Notes)}");
        var doubts = layers.Doubts(enemy, fight).ToArray();
        foreach (var doubt in doubts) output.AppendLine($"  ВНИМАНИЕ: {doubt}");
        if (role.Length == 0) output.AppendLine("  роль не задана, сравнить не с чем: добавьте --role");
        else if (doubts.Length == 0) output.AppendLine("  роль сходится");
    }

    void Suggest(StringBuilder output, EnemyLayers layers, Asset asset, string role, double kind, Dictionary<string, string> keys)
    {
        if (!EnemyLayers.CanWear(asset)) throw new AssetException($"{asset.Name}: этого врага нельзя переодеть, вещи носят только гуманоиды. Его силу меняют damage и ступень");
        if (role.Length == 0) throw new AssetException($"{asset.Name}: роль не задана. Добавьте --role: {string.Join(", ", assets.Rules.Roles.Losses.Keys)}");
        if (assets.Rules.Roles.IsBeyond(role)) throw new AssetException($"{asset.Name}: роль {role} ни подо что не подгоняется, вещи подбирать не нужно. Он дерётся тем, что носит");
        int? act = !keys.TryGetValue("--act", out var number) ? null : int.TryParse(number, out var parsed) && parsed is >= 1 and <= Property.LastAct ? parsed : throw new AssetException($"--act: нужен номер от 1 до {Property.LastAct}");
        if (Text(asset, "faction").Length == 0 && act is null) throw new AssetException($"{asset.Name}: у врага нет фракции. Добавьте --act с номером акта, тогда вещи возьмутся из него");
        if (asset.Values["tier"].GetDecimal() > assets.Rules.Roles.Heroes[^1].Tier) throw new AssetException($"{asset.Name}: считать можно до ступени {assets.Rules.Roles.Heroes[^1].Tier}");
        var pins = new Pins(keys.GetValueOrDefault("--weapon"), keys.GetValueOrDefault("--second"), keys.GetValueOrDefault("--wears"));
        var outfitter = new EnemyOutfitter(assets, items, layers);
        var results = outfitter.Suggest(asset, role, kind, act, pins);

        output.AppendLine(Title(layers.Assemble(asset, new("", "", []), role, kind), layers));
        foreach (var result in results)
        {
            output.AppendLine($"  {result.Source}: проверено комплектов {result.Tried}, {(result.Found.Count > 0 ? "подошли" : "в роль не попал ни один")}");
            if (result.Closest is { } closest) output.AppendLine($"    ближе всех: {Hands(closest.Enemy.Outfit)}; {Clothes(closest.Enemy.Outfit)}; {Price(closest.Fight)}");
            foreach (var (each, index) in result.Found.Select((each, index) => (each, index + 1)))
            {
                var outfit = each.Enemy.Outfit;
                output.AppendLine().AppendLine($"  {index}. {Hands(outfit)}; {Clothes(outfit)}");
                output.AppendLine($"     {Blow(each.Enemy)}, {Price(each.Fight)}, опасность {Danger(each.Fight)}, материала на теле {each.Units}");
                output.AppendLine($"     \"weapon\": {Json(outfit.Weapon)}, \"weapon2\": {Json(outfit.Second)},");
                output.AppendLine($"     \"wears\": {Json(outfit.Wears)}");
            }
        }
        if (results.All(result => result.Found.Count == 0))
            output.AppendLine().AppendLine(act is null ? "Можно поискать в вещах акта: --act 1." : "Вещами в эту роль не попасть. Меняйте роль, силу, ступень или поправку вида.");
        if (asset.Values["spells"].GetArrayLength() > 0) output.AppendLine().AppendLine("Заклинания и приёмы врага не посчитаны.");
        output.AppendLine().Append("Это предложение: в Assets ничего не записано. Добычу drop дописывать не надо, надетое добавит сборщик, когда у врага не будет health.").AppendLine();
    }

    /// <summary>Самый поздний материал среди вещей и добычи врага: по нему видно, для какого он акта. Материалы первого акта не в счёт.</summary>
    (Asset Material, int Act)? LateMaterial(Asset asset)
    {
        Asset? MaterialOf(string item)
        {
            var name = ItemCatalog.WithoutSpells(item);
            return name.StartsWith("material.", StringComparison.OrdinalIgnoreCase) ? items.Material(name["material.".Length..]) : items.Weapon(name)?.Material ?? items.Wear(name)?.Material;
        }
        var late = Outfit.Of(asset).Items.Concat(Outfit.Texts(asset.Values["drop"])).Select(MaterialOf).OfType<Asset>()
            .Select(material => (Material: material, Act: material.Values["acts"].EnumerateArray().Select(act => act.GetInt32()).DefaultIfEmpty(1).Min()))
            .Where(each => each.Act > 1).ToArray();
        return late.Length == 0 ? null : late.MaxBy(each => each.Act);
    }

    Asset Find(string name)
    {
        var all = assets["prefabs"];
        var found = all.Where(asset => asset.RowName.Equals(name, StringComparison.OrdinalIgnoreCase) || asset.Id.ToString() == name).ToArray();
        if (found.Length == 0) found = [.. all.Where(asset => asset.Name.Equals(name, StringComparison.OrdinalIgnoreCase))];
        if (found.Length == 0) throw new AssetException($"Врага \"{name}\" нет в Assets/units");
        if (found.Length > 1) throw new AssetException($"\"{name}\" это не один враг. Уточните: {string.Join(", ", found.Take(12).Select(asset => $"{asset.RowName} (ступень {asset.Values["tier"]})"))}{(found.Length > 12 ? $" и ещё {found.Length - 12}" : "")}");
        return found[0];
    }

    static void Check(IEnumerable<string> mistakes, Asset asset)
    {
        var list = mistakes.Select(mistake => $"{asset.Where}: {mistake}").ToArray();
        if (list.Length > 0) throw new AssetException(list);
    }

    static double Percent(string text) => double.TryParse(text, CultureInfo.InvariantCulture, out var value) && value is > 0 and <= 1000 ? value : throw new AssetException("--kind: нужен процент, например 110");

    string Title(Enemy enemy, EnemyLayers layers)
    {
        var faction = Text(enemy.Asset, "faction");
        return $"{enemy.Asset.Name} ({enemy.Asset.RowName}), ступень {enemy.Asset.Values["tier"]}{(faction.Length > 0 ? $", фракция «{faction}»" : "")}{(enemy.Role.Length > 0 ? $", роль {enemy.Role}: {(assets.Rules.Roles.IsBeyond(enemy.Role) ? "не по силам" : $"нужно {layers.Goal(enemy.Role):0}%")}" : "")}";
    }

    string Hands(Outfit outfit)
    {
        string Name(string name) => items.Weapon(name) is var (form, material) ? $"{form.Name} ({material.Name.ToLowerInvariant()})" : name;
        return (outfit.Weapon.Length > 0 ? Name(outfit.Weapon) : "ничего") + (outfit.Second.Length > 0 ? $" и {Name(outfit.Second)}" : "");
    }

    string Clothes(Outfit outfit) => outfit.Wears.Count == 0 ? "ничего"
        : string.Join(", ", outfit.Wears.GroupBy(name => items.Wear(name)?.Material.Name.ToLowerInvariant() ?? name).Select(group => $"{group.Key}, вещей {group.Count()}"));

    static Fighter With(Fighter hero, int type)
    {
        var share = new float[Fighter.Types];
        share[type] = 1;
        return hero with { Share = share };
    }

    static readonly string[] Types = ["колющий", "рубящий", "дробящий", "огонь", "кислота", "молния", "общий"];

    static string Blow(Enemy enemy)
    {
        static string Hand(Fighter hand) => $"{EnemyLayers.Short(hand.Low * hand.Share.Sum())}–{EnemyLayers.Short(hand.High * hand.Share.Sum())} {string.Join(" и ", Types.Where((_, type) => hand.Share[type] > 0))}";
        var (right, left) = (Hand(enemy.Body), enemy.Body.Left is { } other ? Hand(other) : "");
        return left.Length == 0 ? $"удар {right}" : left == right ? $"удар {right}, руки бьют по очереди" : $"удар правой {right}, левой {left}, по очереди";
    }

    static string Armor(Fighter body)
    {
        string Part(string name, int part) => $"{name} {string.Join('/', Enumerable.Range(0, 3).Select(type => EnemyLayers.Short(body.Armor[part, type])))}";
        return string.Join(", ", Part("голова", 0), Part("корпус", 1), Part("руки", 2), Part("ноги", 4));
    }

    static string Price(FightResult fight) => float.IsFinite(fight.Loss)
        ? $"снимает {EnemyLayers.Percent(fight.Loss)} здоровья героя, ударов до смерти {EnemyLayers.Short(fight.Blows)}, герой побеждает в {EnemyLayers.Percent(fight.Wins)} боёв"
        : "герой его не пробивает";

    /// <summary>Те же границы, что у слова в игре: ThreatOf в Danger.h.</summary>
    public static string Danger(FightResult fight) =>
        fight.Wins < .05f ? "очень высокая или смертельная" : fight.Wins < .5f ? "очень высокая" : fight.Wins < .95f || fight.Loss >= .6f ? "высокая" : fight.Loss >= .35f ? "средняя" : "низкая";

    static string Json(object value) => JsonSerializer.Serialize(value, Compact).Replace("\",\"", "\", \"");
    static readonly JsonSerializerOptions Compact = new() { Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping };
}
