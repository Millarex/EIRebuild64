using System.Buffers.Binary;
using System.Globalization;

namespace EIRebuild64.AssetToolbox;

/// <summary>Чем собранные данные отличаются от файлов автора: по строке на каждое изменённое свойство.</summary>
public static class Comparison
{
    public static List<string> Run(AssetSet assets, AuthorFiles author, BuildOutput ours)
    {
        var result = new List<string>();
        CompareTable(result, assets, "body", new Database(author.Units), new Database(ours.Units), 2);
        CompareTable(result, assets, "units", new Database(author.Units), new Database(ours.Units), 3);
        CompareTable(result, assets, "materials", new Database(author.Items), new Database(ours.Items), 1);
        CompareTable(result, assets, "weapons", new Database(author.Items), new Database(ours.Items), 2);
        var oldItems = new Database(author.Items);
        var newItems = new Database(ours.Items);
        for (byte table = 3; table <= 6; table++)
            CompareTable(result, assets, Builder.ItemSections[table - 3], oldItems, newItems, table);
        var original = new Database(author.Spells);
        var built = new Database(ours.Spells);
        CompareTable(result, assets, "spells", original, built, 1);
        CompareTable(result, assets, "runes", original, built, 2);
        var tables = new System.Text.UTF8Encoding(false).GetString(ours.Tables);
        foreach (var (kind, section) in new[] { ("prefabs", "units"), ("materials", "materials"), ("weapons", "weapons") })
            CompareLua(result, assets, kind, section, author.TablesText, tables);
        return result;
    }

    static void CompareTable(List<string> result, AssetSet assets, string section, Database author, Database ours, byte table)
    {
        var (old, now) = (author.Table(table), ours.Table(table));
        for (var row = 0; row < Math.Max(old.Count, now.Count); row++)
        {
            if (row >= old.Count) { result.Add($"{Name(now[row].Data)}: новая запись"); continue; }
            if (row >= now.Count) { result.Add($"{Name(old[row].Data)}: записи нет"); continue; }
            var name = Name(old[row].Data);
            var (before, after) = (Tlv.Read(old[row].Data), Tlv.Read(now[row].Data));
            if (!before.Select(field => field.Id).SequenceEqual(after.Select(field => field.Id))) { result.Add($"{name}: другой набор полей"); continue; }
            foreach (var (a, b) in before.Zip(after).Where(pair => !pair.First.Data.AsSpan().SequenceEqual(pair.Second.Data)))
            {
                var found = false;
                foreach (var property in assets.Properties[section].Where(property => property.InBase))
                {
                    foreach (var address in property.Fields.Where(address => address.Field == a.Id))
                    {
                        var (x, y) = (Part(a.Data, address), Part(b.Data, address));
                        if (x.AsSpan().SequenceEqual(y)) continue;
                        result.Add($"{name}: {property.Key} ({property.Name}{(property.Type == "range" ? address == property.Fields.First() ? ", от" : ", разброс" : "")}) {Show(property.Type, x)} -> {Show(property.Type, y)}");
                        found = true;
                    }
                }
                if (!found) result.Add($"{name}: поле {a.Id} записано иначе");
            }
        }
    }

    static string Name(byte[] record) => Tlv.String(Tlv.Read(record).First(field => field.Id == 0).Data);

    static byte[] Part(byte[] data, FieldAddress address) =>
        address.Nested is { } inner ? Tlv.Read(data).First(field => field.Id == inner).Data
        : address.Index is { } index ? data[(index * 4)..(index * 4 + 4)] : data;

    static string Show(string type, byte[] data) => type switch
    {
        "float" or "range" => BinaryPrimitives.ReadSingleLittleEndian(data).ToString(CultureInfo.InvariantCulture),
        "uint" => BinaryPrimitives.ReadUInt32LittleEndian(data).ToString(CultureInfo.InvariantCulture),
        "int" => BinaryPrimitives.ReadInt32LittleEndian(data).ToString(CultureInfo.InvariantCulture),
        "string" => $"\"{Tlv.String(data)}\"",
        "strings" => $"[{string.Join(", ", Tlv.Read(data).Select(item => Tlv.String(item.Data)))}]",
        _ when type.StartsWith("float[", StringComparison.Ordinal) => $"[{string.Join(", ", Enumerable.Range(0, data.Length / 4).Select(i => BinaryPrimitives.ReadSingleLittleEndian(data.AsSpan(i * 4)).ToString(CultureInfo.InvariantCulture)))}]",
        _ => Convert.ToHexString(data),
    };

    static void CompareLua(List<string> result, AssetSet assets, string kind, string section, string author, string ours)
    {
        foreach (var table in assets.Properties[section].Where(property => property.InLua).GroupBy(property => property.LuaTable))
        {
            if (table.First().Type == "member")
            {
                var (was, has) = (LuaTables.Members(author, table.Key), LuaTables.Members(ours, table.Key));
                result.AddRange(assets[kind].Where(asset => was.Contains(asset.RowName) != has.Contains(asset.RowName))
                    .Select(asset => $"{asset.RowName}: {table.First().Key} ({table.First().Name}) {was.Contains(asset.RowName)} -> {has.Contains(asset.RowName)}"));
                continue;
            }
            var (old, now) = (LuaTables.Rows(author, table.Key), LuaTables.Rows(ours, table.Key));
            foreach (var asset in assets[kind])
            {
                var (a, b) = (old.GetValueOrDefault(asset.RowName), now.GetValueOrDefault(asset.RowName));
                if (a is null || b is null)
                {
                    if (a != b) result.Add($"{asset.RowName}: строка в {table.Key} {(a is null ? "появилась" : "пропала")}");
                    continue;
                }
                for (var i = 0; i < Math.Max(a.Length, b.Length); i++)
                {
                    var (x, y) = (i < a.Length ? a[i] : "nil", i < b.Length ? b[i] : "nil");
                    if (LuaTables.SameValue(x, y)) continue;
                    var property = table.FirstOrDefault(item => item.LuaColumn == i + 2);
                    result.Add($"{asset.RowName}: {(property is null ? $"{table.Key}, столбец {i + 2}" : $"{property.Key} ({property.Name})")} {x} -> {y}");
                }
            }
        }
    }
}
