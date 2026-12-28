using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace EIRebuild64.Assets;

/// <summary>Файлы версии мода, от которой мы отталкиваемся: Assets/_author/версия.</summary>
public sealed class AuthorFiles(string assets)
{
    public const string Version = "0.12";
    static readonly UTF8Encoding Utf8 = new(false, true);

    public byte[] Units { get; } = File.ReadAllBytes(Path.Combine(assets, "_author", Version, "units.udb"));
    public byte[] Items { get; } = File.ReadAllBytes(Path.Combine(assets, "_author", Version, "items.idb"));
    public byte[] Tables { get; } = File.ReadAllBytes(Path.Combine(assets, "_author", Version, "tables.lua"));
    /// <summary>Знак BOM в начале остаётся частью текста, поэтому запись вернёт те же байты.</summary>
    public string TablesText => Utf8.GetString(Tables);
}

public sealed record BuildOutput(byte[] Units, byte[] Items, byte[] Tables)
{
    public static readonly string[] Names = ["units.udb", "items.idb", "tables.lua"];
    public IEnumerable<(string Name, byte[] Data)> Files => Names.Zip([Units, Items, Tables]);
}

/// <summary>Собирает из ассетов базы и таблицы Lua. Всё, что ещё не переехало в Assets, берёт из файлов автора.</summary>
public sealed partial class Builder(AssetSet assets, AuthorFiles author, Problems problems)
{
    const byte Species = 2, Prefabs = 3, Materials = 1, Weapons = 2;

    public BuildOutput Build()
    {
        var units = new Database(author.Units);
        var items = new Database(author.Items);
        items.Replace(Materials, assets["materials"].Select(asset => Record(asset, "materials")));
        items.Replace(Weapons, assets["weapons"].Select(asset => Record(asset, "weapons")));
        CheckItemNames(units, items);
        CheckRoles();
        problems.ThrowIfAny();
        Assemble();
        problems.ThrowIfAny();
        units.Replace(Species, assets["species"].Select(asset => Record(asset, "body")));
        units.Replace(Prefabs, assets["prefabs"].Select(asset => Record(asset, "units")));
        problems.ThrowIfAny();
        return new(units.Save(), items.Save(), new UTF8Encoding(false).GetBytes(Tables()));
    }

    /// <summary>Врагов без health собирает из слоёв и предупреждает, если роль не сошлась.</summary>
    void Assemble()
    {
        var layered = assets["prefabs"].Where(asset => asset.Layered).ToArray();
        if (layered.Length == 0) return;
        var layers = new EnemyLayers(assets, new ItemCatalog(assets, author.Items));
        foreach (var asset in layered)
        {
            var outfit = Outfit.Of(asset);
            var mistakes = layers.Mistakes(asset, outfit, EnemyRules.Role(asset)).ToArray();
            foreach (var mistake in mistakes) problems.Error(asset.Where, mistake);
            if (mistakes.Length > 0) continue;
            var enemy = layers.Assemble(asset, outfit, EnemyRules.Role(asset), asset.Values["kindHealth"].GetDouble());
            foreach (var doubt in layers.Doubts(enemy, Fight.Run(enemy.Hero, enemy.Body))) problems.Warn(asset.Where, doubt);
            layers.Write(enemy);
        }
    }

    void CheckRoles()
    {
        var roles = assets.Rules.Roles;
        foreach (var asset in assets["prefabs"])
        {
            if (EnemyRules.Role(asset) is not { Length: > 0 } role || asset.Layered) continue;
            if (!roles.Losses.ContainsKey(role)) problems.Error(asset.Where, $"роли {role} нет в rules/enemies.json. Есть: {string.Join(", ", roles.Losses.Keys)}");
            if (roles.IsBeyond(role)) problems.Error(asset.Where, $"роль {role} не задаёт урон, она только для врага, собранного из слоёв. Уберите health или role");
            if (asset.Values["tier"].GetDecimal() > roles.Heroes[^1].Tier) problems.Error(asset.Where, $"роль считается до ступени {roles.Heroes[^1].Tier}: дальше в rules/enemies.json нет героя");
            // У врага с оружием урон лежит в самом оружии, по роли его не вывести.
            if (asset.Values["damage"].EnumerateArray().All(value => value.GetDouble() <= 0) || asset.Values["weapon"].GetString() is { Length: > 0 })
                problems.Error(asset.Where, "роль работает только у врага с родным оружием: нужен свой урон damage и пустое weapon");
        }
    }

    byte[] Record(Asset asset, string section)
    {
        var fields = new SortedDictionary<byte, byte[]> { [0] = Tlv.String(asset.RowName) };
        if (asset.Species is not null) fields[1] = Tlv.String(asset.Species.RowName);
        var nested = new SortedDictionary<byte, SortedDictionary<byte, byte[]>>();
        var numbers = new SortedDictionary<byte, SortedDictionary<int, byte[]>>();
        foreach (var property in assets.Properties[section].Where(property => property.InBase))
        {
            var value = section == "units" && property.Key == "health" ? JsonSerializer.SerializeToElement(assets.Rules.Health(asset)) : asset.Values[property.Key];
            foreach (var (address, data) in property.Fields.Zip(property.Encode(value)))
            {
                if (address.Nested is { } inner) Inside(nested, address.Field).Add(inner, data);
                else if (address.Index is { } index) Inside(numbers, address.Field).Add(index, data);
                else fields.Add(address.Field, data);
            }
        }
        foreach (var (field, inner) in nested) fields.Add(field, Tlv.Write(inner.Select(item => (item.Key, item.Value))));
        foreach (var (field, list) in numbers) fields.Add(field, [.. list.Values.SelectMany(item => item)]);
        return Tlv.Write(fields.Select(item => (item.Key, item.Value)));
    }

    static SortedDictionary<TKey, byte[]> Inside<TKey>(SortedDictionary<byte, SortedDictionary<TKey, byte[]>> all, byte field) where TKey : notnull
    {
        if (!all.TryGetValue(field, out var inner)) all.Add(field, inner = []);
        return inner;
    }

    string Tables()
    {
        var text = author.TablesText;
        (string Kind, string Section)[] tables = [("prefabs", "units"), ("materials", "materials"), ("weapons", "weapons")];
        foreach (var (kind, section) in tables)
        {
            foreach (var table in assets.Properties[section].Where(property => property.InLua).GroupBy(property => property.LuaTable))
            {
                var rows = assets[kind].Select(asset => Row(asset, [.. table])).OfType<string>();
                text = LuaTables.Replace(text, table.Key, LuaTables.Body(rows));
            }
        }
        // Этих таблиц у автора нет, их читает движок: CModPackage::ReadOwnTable.
        var veins = assets.Veins.Select(vein => $"{{{LuaTables.Quote(vein.Map)},{vein.Object},{LuaTables.Quote(vein.Material.RowName)},{vein.Amount}}}");
        var rewards = assets.Rewards.Select(reward => $"{{{LuaTables.Quote(reward.Briefing)},{LuaTables.Quote("instruction weapon." + reward.Blueprint.RowName)}}}");
        text += Own("MineralVeins", veins) + Own("QuestRewards", rewards);
        foreach (var (kind, section) in tables)
            foreach (var property in assets.Properties[section].Where(property => property.IsOwn))
                text += Own(property.LuaTable, assets[kind].Select(asset => $"{{{LuaTables.Quote(asset.RowName)},{Number(asset.Values[property.Key])}}}"));
        // Множитель урона врага, процент. Без строки урон как в моде.
        text += Own("EnemyDamage", assets["prefabs"].Select(asset => (asset.RowName, Damage: assets.Rules.Damage(asset))).Where(row => row.Damage != 100)
            .Select(row => $"{{{LuaTables.Quote(row.RowName)},{row.Damage.ToString("0.##", CultureInfo.InvariantCulture)}}}"));
        return text;
    }

    static string Own(string table, IEnumerable<string> rows) => $"\r\n{table} = {LuaTables.Body(rows)}\r\n";

    string? Row(Asset asset, Property[] properties)
    {
        var name = LuaTables.Quote(asset.RowName);
        var first = asset.Values.GetValueOrDefault(properties[0].Key);
        if (properties[0].Type == "member") return first.GetBoolean() ? $"[{name}] = true" : null;
        if (properties[0].Type == "rowValues") return first.GetArrayLength() == 0 ? null : $"{{{name},{string.Join(',', first.EnumerateArray().Select(Number))}}}";
        if (!assets.HasLuaRow(asset, properties.First(property => property.Type != "row"))) return null;
        var columns = properties.Where(property => property.Type != "row").OrderBy(property => property.LuaColumn).ToArray();
        for (var i = 0; i < columns.Length; i++)
            if (columns[i].LuaColumn != i + 2) throw new AssetException($"properties.json: в таблице {columns[i].LuaTable} пропущен столбец {i + 2}");
        return $"{{{name},{string.Join(',', columns.Select(column => Number(asset.Values[column.Key])))}}}";
    }

    static string Number(JsonElement value) => value.GetRawText();

    // Вещи в добыче и снаряжении пока записаны именами мода. Проверяем, что форма и материал существуют.

    [GeneratedRegex(@"\s*[\[{].*$")] private static partial Regex Suffix();
    static readonly string[] ItemProperties = ["drop", "wears", "weapon", "weapon2"];
    // Нетипичные начала имён: добыча материалом, а не вещью.
    static readonly string[] Special = ["material", "quest", "item"];

    void CheckItemNames(Database authorUnits, Database items)
    {
        var forms = new HashSet<string>(Special, StringComparer.OrdinalIgnoreCase);
        for (byte table = 2; table <= 6; table++) forms.UnionWith(items.Names(table));
        var materials = new HashSet<string>(items.Names(Materials), StringComparer.OrdinalIgnoreCase);
        // Имена, которые не нашлись, но так записаны у автора, оставляем: в этом шаге игра не должна измениться.
        var known = new HashSet<string>(authorUnits.Table(Prefabs).SelectMany(record => Tlv.Read(record.Data)).SelectMany(field => field.Id switch
        {
            29 or 32 => Tlv.Read(field.Data).Select(item => Tlv.String(item.Data)),
            33 or 42 => [Tlv.String(field.Data)],
            _ => [],
        }));
        foreach (var asset in assets["prefabs"])
        {
            foreach (var key in ItemProperties)
            {
                var value = asset.Values[key];
                foreach (var name in value.ValueKind == JsonValueKind.Array ? value.EnumerateArray().Select(item => item.GetString()!) : [value.GetString()!])
                {
                    if (name.Length == 0 || known.Contains(name)) continue;
                    var parts = Suffix().Replace(name, "").Split('.', 2);
                    if (!forms.Contains(parts[0])) problems.Error(asset.Where, $"{key}: вещи \"{parts[0]}\" нет в базе (\"{name}\")");
                    else if (parts.Length > 1 && !materials.Contains(parts[1])) problems.Error(asset.Where, $"{key}: материала \"{parts[1]}\" нет в базе (\"{name}\")");
                }
            }
        }
    }
}
