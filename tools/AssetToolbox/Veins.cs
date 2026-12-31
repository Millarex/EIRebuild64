using System.Text.Json;

namespace EIRebuild64.AssetToolbox;

/// <summary>Рудная жила: камень, который уже стоит на карте, и что с него собирают.</summary>
public sealed record Vein(string Map, string Location, int Object, Asset Material, int Amount);

// Жилы лежат у своей локации: maps/<файл карты>/veins.json. Сама карта не меняется.
public sealed partial class AssetSet
{
    public const int VeinAmountLimit = 99;
    readonly List<Vein> veins = [];

    public IReadOnlyList<Vein> Veins => veins;

    void LoadVeins()
    {
        var folder = Path.Combine(root, "maps");
        if (!Directory.Exists(folder)) return;
        foreach (var path in Directory.EnumerateDirectories(folder).Select(map => Path.Combine(map, "veins.json")).Where(File.Exists).Order(StringComparer.Ordinal))
        {
            var map = Path.GetFileName(Path.GetDirectoryName(path)!);
            var file = $"maps/{map}/veins.json";
            if (Open(path) is not { } document) continue;
            CheckKeys(document, file, "$schema", "name", "note", "veins");
            if (map != map.ToLowerInvariant()) problems.Error(file, "имя папки пишем строчными буквами, как файл карты без .mob");
            var location = Text(document, "name");
            if (location is null) problems.Error(file, "нет названия локации name");
            foreach (var item in Items(document, "veins")) AddVein(item, map, location ?? map, file);
        }
    }

    void AddVein(JsonElement item, string map, string location, string file)
    {
        var where = $"{file}, камень {(item.TryGetProperty("object", out var number) ? number.GetRawText() : "без номера")}";
        foreach (var field in item.EnumerateObject())
        {
            if (field.Name is not ("object" or "material" or "amount" or "note")) problems.Error(where, $"ключа {field.Name} здесь быть не может. Возможны: object, material, amount, note");
        }
        var id = Whole(item, "object", int.MaxValue, where);
        var amount = Whole(item, "amount", VeinAmountLimit, where);
        var reference = Text(item, "material") ?? "";
        var (label, guid) = SplitReference(reference);
        var material = assets["materials"].FirstOrDefault(asset => asset.Id == guid);
        if (material is null) problems.Error(where, $"material \"{reference}\" никуда не ведёт. Нужна ссылка вида \"Подпись | GUID\" на материал из items/materials.json");
        else if (label != material.Name) problems.Warn(where, $"в material подпись \"{label}\", а материал называется \"{material.Name}\". Работает GUID, подпись стоит поправить");
        if (id is null || amount is null || material is null) return;
        if (veins.Any(vein => vein.Map == map && vein.Object == id)) problems.Error(where, "этот камень уже записан выше");
        else veins.Add(new(map, location, id.Value, material, amount.Value));
    }

    int? Whole(JsonElement item, string key, int maximum, string where)
    {
        if (item.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.Number && value.TryGetInt32(out var number) && number >= 1 && number <= maximum) return number;
        problems.Error(where, $"{key}: нужно целое число от 1{(maximum == int.MaxValue ? "" : $" до {maximum}")}");
        return null;
    }
}
