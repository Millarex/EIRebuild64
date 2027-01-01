using System.Buffers.Binary;
using System.Globalization;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace EIRebuild64.AssetToolbox;

/// <summary>
/// Одно свойство из Assets/properties.json. Адрес at говорит, где оно лежит в сборке:
/// "units.udb/3/9" поле записи, "units.udb/3/25[0]" число в массиве, "units.udb/3/27/0" вложенное поле,
/// "a+b" два поля для пары от и до, "lua:UnitStat/3" столбец таблицы, "lua:UnitStat" вся строка таблицы,
/// "own:LootNorm" наша таблица, которой у автора нет, "build:health" нужно только сборщику и в игру не попадает.
/// </summary>
public sealed partial record Property(string Key, string At, string Type, string Name, string Group, string Unit)
{
    [GeneratedRegex(@"^(\w+)\[(\d+)\]$")] private static partial Regex ArrayType();

    public const int LastAct = 3;

    public bool InLua => At.StartsWith("lua:", StringComparison.Ordinal);
    public bool IsOwn => At.StartsWith("own:", StringComparison.Ordinal);
    public bool IsBuild => At.StartsWith("build:", StringComparison.Ordinal);
    public bool InBase => !InLua && !IsOwn && !IsBuild;
    public string LuaTable => At[4..].Split('/')[0];
    public int LuaColumn => At.Contains('/') ? int.Parse(At.Split('/')[1], CultureInfo.InvariantCulture) : 0;
    public IEnumerable<FieldAddress> Fields => At.Split('+').Select(FieldAddress.Parse);

    /// <summary>Тип числа и длина для записей вида "float[7]", иначе null.</summary>
    public (string Item, int Count)? Array => ArrayType().Match(Type) is { Success: true } match
        ? (match.Groups[1].Value, int.Parse(match.Groups[2].Value, CultureInfo.InvariantCulture)) : null;

    /// <summary>Что не так со значением, или null.</summary>
    public string? Check(JsonElement value)
    {
        if (Array is { } array)
        {
            return value.ValueKind == JsonValueKind.Array && value.GetArrayLength() == array.Count && value.EnumerateArray().All(item => IsNumber(array.Item, item))
                ? null : $"нужен список из {array.Count} чисел";
        }
        return Type switch
        {
            "bool" or "row" or "member" => value.ValueKind is JsonValueKind.True or JsonValueKind.False ? null : "нужно true или false",
            "code" => IsCode(value) ? null : "нужен код до трёх символов",
            "codes" => value.ValueKind == JsonValueKind.Array && value.EnumerateArray().All(IsCode) ? null : "нужен список кодов рун",
            "string" => IsText(value) ? null : "нужна строка из символов кодировки 1251",
            "strings" => value.ValueKind == JsonValueKind.Array && value.EnumerateArray().All(IsText) ? null : "нужен список строк",
            "rowValues" => value.ValueKind == JsonValueKind.Array && value.EnumerateArray().All(item => IsNumber("number", item)) ? null : "нужен список чисел",
            "bits" => value.ValueKind == JsonValueKind.Array && value.EnumerateArray().All(item => item.ValueKind == JsonValueKind.Number && item.TryGetInt32(out var bit) && bit is >= 1 and <= 32)
                ? null : "нужен список номеров от 1 до 32",
            "acts" => value.ValueKind == JsonValueKind.Array && value.EnumerateArray().All(item => IsNumber("uint", item) && item.GetUInt32() is >= 1 and <= LastAct)
                && value.EnumerateArray().Select(item => item.GetUInt32()).Distinct().Count() == value.GetArrayLength() ? null : $"нужен список разных актов от 1 до {LastAct}, пустой список значит «ни в одном»",
            "range" => value.ValueKind == JsonValueKind.Array && value.GetArrayLength() == 2 && value.EnumerateArray().All(item => IsNumber("float", item))
                ? value[0].GetDecimal() <= value[1].GetDecimal() ? null : "первое число больше второго" : "нужна пара чисел [от, до]",
            "float" or "uint" or "int" or "number" => IsNumber(Type, value) ? null : Type switch { "uint" => "нужно целое число не меньше нуля", "int" => "нужно целое число", _ => "нужно число" },
            _ => $"в properties.json неизвестный тип {Type}",
        };
    }

    static bool IsCode(JsonElement value) => IsText(value) && value.GetString()!.Length <= 3;

    static bool IsText(JsonElement value)
    {
        if (value.ValueKind != JsonValueKind.String || value.GetString()!.Contains('\0')) return false;
        try { Tlv.Text.GetByteCount(value.GetString()!); return true; }
        catch (System.Text.EncoderFallbackException) { return false; }
    }

    static bool IsNumber(string type, JsonElement value) => value.ValueKind == JsonValueKind.Number && type switch
    {
        "uint" => value.TryGetUInt32(out _),
        "int" => value.TryGetInt32(out _),
        "byte" => value.TryGetByte(out _),
        "float" => float.IsFinite(value.GetSingle()),
        _ => double.IsFinite(value.GetDouble()),
    };

    /// <summary>Содержимое полей базы в том же порядке, что Fields.</summary>
    public byte[][] Encode(JsonElement value)
    {
        if (Array is { } array) return [[.. value.EnumerateArray().SelectMany(item => EncodeNumber(array.Item, item))]];
        return Type switch
        {
            "bool" => [[(byte)(value.GetBoolean() ? 1 : 0)]],
            "code" => [Code(value)],
            "codes" => [Tlv.Write(value.EnumerateArray().Select(item => ((byte)1, Code(item))))],
            "string" => [Tlv.String(value.GetString()!)],
            "strings" => [Tlv.Write(value.EnumerateArray().Select(item => ((byte)1, Tlv.String(item.GetString()!))))],
            "bits" => [EncodeUInt(value.EnumerateArray().Aggregate(0u, (mask, bit) => mask | 1u << (bit.GetInt32() - 1)))],
            // В базе лежат начало и разброс. Вычитаем десятичные числа, чтобы не набрать ошибку округления.
            "range" => [EncodeFloat(value[0].GetSingle()), EncodeFloat((float)(value[1].GetDecimal() - value[0].GetDecimal()))],
            _ => [EncodeNumber(Type, value)],
        };
    }

    static byte[] Code(JsonElement value) => Tlv.Text.GetBytes(value.GetString()!.PadRight(4, (char)0));

    static byte[] EncodeNumber(string type, JsonElement value) => type switch
    {
        "float" => EncodeFloat(value.GetSingle()),
        "uint" => EncodeUInt(value.GetUInt32()),
        "int" => EncodeUInt(unchecked((uint)value.GetInt32())),
        "byte" => [value.GetByte()],
        _ => throw new AssetException($"properties.json: тип {type} нельзя записать в базу"),
    };

    static byte[] EncodeUInt(uint value) { var data = new byte[4]; BinaryPrimitives.WriteUInt32LittleEndian(data, value); return data; }
    static byte[] EncodeFloat(float value) { var data = new byte[4]; BinaryPrimitives.WriteSingleLittleEndian(data, value); return data; }
}

/// <summary>Место в базе: файл, таблица, поле, а также вложенное поле или номер числа в массиве, если они есть.</summary>
public sealed record FieldAddress(string File, byte Table, byte Field, byte? Nested, int? Index)
{
    public static FieldAddress Parse(string text)
    {
        var parts = text.Split('/');
        int? index = null;
        if (parts[^1].EndsWith(']'))
        {
            var bracket = parts[^1].IndexOf('[');
            index = int.Parse(parts[^1][(bracket + 1)..^1], CultureInfo.InvariantCulture);
            parts[^1] = parts[^1][..bracket];
        }
        byte Number(int position) => byte.Parse(parts[position], CultureInfo.InvariantCulture);
        return new(parts[0], Number(1), Number(2), parts.Length > 3 ? Number(3) : null, index);
    }
}

/// <summary>Справочник свойств: разделы units, body, materials и weapons.</summary>
public sealed class PropertyTable
{
    public static readonly string[] RowSections = ["materials", "weapons", "spells", "runes", "armor", "quick", "questItems", "loot"];
    public static readonly string[] Sections = ["units", "body", .. RowSections];
    readonly Dictionary<string, List<Property>> sections = [];

    public PropertyTable(string assets)
    {
        using var document = Json.Load(Path.Combine(assets, "properties.json"));
        foreach (var section in Sections)
        {
            sections[section] = [.. document.RootElement.GetProperty(section).EnumerateArray().Select(item =>
            {
                string Text(string key) => item.TryGetProperty(key, out var value) ? value.GetString()! : "";
                return new Property(Text("key"), Text("at"), Text("type"), Text("name"), Text("group"), Text("unit"));
            })];
        }
    }

    public IReadOnlyList<Property> this[string section] => sections[section];
}

public static class Json
{
    public static JsonDocument Load(string file)
    {
        try { return JsonDocument.Parse(File.ReadAllBytes(file), new JsonDocumentOptions { AllowDuplicateProperties = false }); }
        catch (JsonException error)
        {
            var line = error.LineNumber is { } number ? $", строка {number + 1}" : "";
            throw new AssetException($"{Path.GetFileName(file)}{line}: файл не читается как JSON. {error.Message}");
        }
    }
}
