using System.Text.Json;
using System.Text.Json.Nodes;

namespace EIRebuild64.AssetToolbox;

/// <summary>Вид, префаб, материал или форма оружия со значениями, собранными со всех слоёв.</summary>
public sealed class Asset
{
    public required string Kind { get; init; }
    public required Guid Id { get; init; }
    public required string Name { get; init; }
    public required string File { get; init; }
    public required string? Game { get; init; }
    public required Dictionary<string, JsonElement> Values { get; init; }
    public Asset? Species { get; init; }
    /// <summary>Здоровье не записано: врага собирает из слоёв EnemyLayers.</summary>
    public bool Layered { get; init; }

    /// <summary>Имя строки в базе: имя мода или созданное сборщиком.</summary>
    public string RowName { get; set; } = "";
    public string Where => $"{File}, \"{Name}\" {(Game is null ? Id.ToString() : $"({Game})")}";
}

/// <summary>Читает Assets/, складывает слои и проверяет всё, что можно проверить до записи базы.</summary>
public sealed partial class AssetSet
{
    public static readonly string[] Kinds = ["species", "prefabs", .. PropertyTable.RowSections];
    const string Separator = " | ";

    readonly string root;
    readonly Problems problems;
    readonly Dictionary<Guid, string> owners = [];
    readonly Dictionary<string, List<Asset>> assets = Kinds.ToDictionary(kind => kind, _ => new List<Asset>());

    public PropertyTable Properties { get; }
    /// <summary>Ассеты вида kind в порядке строк базы.</summary>
    public IReadOnlyList<Asset> this[string kind] => assets[kind];
    /// <summary>Появились новые строки: rows.json надо записать.</summary>
    public bool RowsChanged { get; private set; }

    public AssetSet(string root, Problems problems)
    {
        this.root = root;
        this.problems = problems;
        Properties = new PropertyTable(root);
        LoadRules();
        LoadUnits();
        foreach (var section in PropertyTable.RowSections) LoadItems(section);

        problems.ThrowIfAny();
        AssignRows();
        LoadVeins();
        LoadRewards();
        problems.ThrowIfAny();
    }

    // Враги: base -> species -> variant -> prefab.

    sealed record Layer(Dictionary<string, JsonElement> Body, Dictionary<string, JsonElement> Values, string Name);

    void LoadUnits()
    {
        var bases = LoadBases();
        foreach (var path in Directory.EnumerateFiles(Path.Combine(root, "units"), "*.json").Order(StringComparer.Ordinal))
        {
            var file = "units/" + Path.GetFileName(path);
            if (Path.GetFileName(path).StartsWith('_')) continue;
            if (Open(path) is not { } species) continue;
            CheckKeys(species, file, "$schema", "id", "game", "name", "note", "extends", "body", "defaults", "variants", "prefabs");
            if (Extends(species, file, bases) is not { } parent) continue;
            var asset = Create("species", species, file, Merge(parent.Body, Section(species, "body"), "body", file), null);
            if (asset is null) continue;
            var values = Merge(parent.Values, Section(species, "defaults"), "units", file);
            foreach (var variant in Items(species, "variants"))
            {
                var where = $"{file}, \"{Text(variant, "name")}\"";
                CheckKeys(variant, where, "name", "note", "defaults", "prefabs");
                AddPrefabs(variant, file, Merge(values, Section(variant, "defaults"), "units", where), asset);
            }
            AddPrefabs(species, file, values, asset);
        }
    }

    Dictionary<Guid, Layer> LoadBases()
    {
        const string file = "units/_base.json";
        var result = new Dictionary<Guid, Layer>();
        if (Open(Path.Combine(root, file)) is not { } document) return result;
        CheckKeys(document, file, "$schema", "note", "bases");
        foreach (var item in Items(document, "bases"))
        {
            var where = $"{file}, \"{Text(item, "name")}\"";
            CheckKeys(item, where, "id", "name", "note", "extends", "body", "defaults");
            if (TakeId(item, where) is not { } id) continue;
            // Основа может продолжать только ту, что описана выше: так цикл невозможен.
            var parent = item.TryGetProperty("extends", out _) ? Extends(item, where, result) : new Layer([], [], "");
            if (parent is null) continue;
            result[id] = new(Merge(parent.Body, Section(item, "body"), "body", where),
                Merge(parent.Values, Section(item, "defaults"), "units", where), Text(item, "name") ?? "");
        }
        return result;
    }

    void AddPrefabs(JsonElement owner, string file, Dictionary<string, JsonElement> values, Asset species)
    {
        foreach (var item in Items(owner, "prefabs")) Create("prefabs", item, file, MergeRow(values, item, "units", file), species);
    }

    // Вещи: общие значения -> группа -> строка.

    void LoadItems(string kind)
    {
        var folder = kind is "spells" or "runes" ? "magic" : "items";
        var file = $"{folder}/{kind}.json";
        if (Open(Path.Combine(root, file)) is not { } document) return;
        CheckKeys(document, file, "$schema", "note", "defaults", "groups");
        var common = Merge([], Section(document, "defaults"), kind, file);
        foreach (var group in Items(document, "groups"))
        {
            var where = $"{file}, \"{Text(group, "name")}\"";
            CheckKeys(group, where, "name", "note", "defaults", "items");
            var values = Merge(common, Section(group, "defaults"), kind, where);
            foreach (var item in Items(group, "items")) Create(kind, item, file, MergeRow(values, item, kind, file), null);
        }
    }

    // Чтение записей.

    Asset? Create(string kind, JsonElement item, string file, Dictionary<string, JsonElement> values, Asset? species)
    {
        var name = Text(item, "name");
        var game = Text(item, "game");
        var label = name ?? game ?? "без имени";
        if (TakeId(item, $"{file}, \"{label}\"") is not { } id) return null;
        var asset = new Asset { Kind = kind, Id = id, Name = label, File = file, Game = game, Values = values, Species = species, Layered = kind == "prefabs" && !values.ContainsKey("health") };
        // Норма добычи идёт по ступени, своё число пишут только исключениям.
        if (kind == "prefabs" && !values.ContainsKey("lootNorm") && values.TryGetValue("tier", out var tier))
            values["lootNorm"] = JsonSerializer.SerializeToElement(Rules.NormOf(tier.GetInt32()));
        if (name is null && game is null) problems.Error(asset.Where, "у нового ассета нет подписи name");
        foreach (var property in Properties[kind switch { "species" => "body", "prefabs" => "units", _ => kind }])
        {
            if (values.ContainsKey(property.Key) || asset.Layered && property.Key == "health" || property.InLua && !HasLuaRow(asset, property)) continue;
            problems.Error(asset.Where, $"не задано {property.Key} ({property.Name}) ни у него, ни в слоях выше");
        }
        if (kind == "prefabs" && values.TryGetValue("faction", out var faction) && faction.GetString() is { Length: > 0 } clan && !Rules.Factions.Contains(clan))
            problems.Error(asset.Where, $"фракции {clan} нет в rules/enemies.json. Есть: {string.Join(", ", Rules.Factions)}");
        assets[kind].Add(asset);
        return asset;
    }

    /// <summary>Есть ли у ассета строка в таблице Lua, к которой относится столбец.</summary>
    public bool HasLuaRow(Asset asset, Property column)
    {
        var row = Properties[asset.Kind == "prefabs" ? "units" : asset.Kind].FirstOrDefault(item => item.Type == "row" && item.LuaTable == column.LuaTable);
        return row is null || row == column || !asset.Values.TryGetValue(row.Key, out var value) || value.GetBoolean();
    }

    JsonElement? Open(string path)
    {
        try
        {
            using var document = Json.Load(path);
            if (document.RootElement.ValueKind == JsonValueKind.Object) return document.RootElement.Clone();
            problems.Error(Path.GetFileName(path), "в файле должен быть один объект");
        }
        catch (AssetException error) { problems.Errors.AddRange(error.Errors); }
        catch (IOException error) { problems.Error(Path.GetFileName(path), $"файл не открывается. {error.Message}"); }
        return null;
    }

    Guid? TakeId(JsonElement item, string where)
    {
        if (Text(item, "id") is not { } text) problems.Error(where, $"нет id. Можно взять новый: {Guid.NewGuid()}");
        else if (!Guid.TryParseExact(text, "D", out var id)) problems.Error(where, $"id \"{text}\" не похож на GUID. Можно взять новый: {Guid.NewGuid()}");
        else if (!owners.TryAdd(id, where)) problems.Error(where, $"id {id} уже занят: {owners[id]}. Для копии возьмите новый: {Guid.NewGuid()}");
        else return id;
        return null;
    }

    Layer? Extends(JsonElement item, string where, Dictionary<Guid, Layer> layers)
    {
        var text = Text(item, "extends") ?? "";
        var (label, id) = SplitReference(text);
        if (id is null || !layers.TryGetValue(id.Value, out var layer))
        {
            problems.Error(where, $"extends \"{text}\" никуда не ведёт. Нужна ссылка вида \"Подпись | GUID\" на основу из units/_base.json");
            return null;
        }
        if (label != layer.Name) problems.Warn(where, $"в extends подпись \"{label}\", а основа называется \"{layer.Name}\". Работает GUID, подпись стоит поправить");
        return layer;
    }

    static (string Label, Guid? Id) SplitReference(string text)
    {
        var at = text.LastIndexOf(Separator, StringComparison.Ordinal);
        return at >= 0 && Guid.TryParseExact(text[(at + Separator.Length)..], "D", out var id) ? (text[..at], id) : (text, null);
    }

    static string? Text(JsonElement item, string key) =>
        item.ValueKind == JsonValueKind.Object && item.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    static JsonElement? Section(JsonElement item, string key) => item.TryGetProperty(key, out var value) ? value : null;

    static IEnumerable<JsonElement> Items(JsonElement item, string key) =>
        item.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.Array ? value.EnumerateArray().Where(entry => entry.ValueKind == JsonValueKind.Object) : [];

    static readonly string[] Lists = ["variants", "prefabs", "bases", "groups", "items", "veins", "rewards", "lootNorm", "roles", "heroes", "factions", "models"];
    static readonly string[] Sections = ["body", "defaults", "health", "damage", "waiting", "layers"];

    void CheckKeys(JsonElement item, string where, params string[] allowed)
    {
        foreach (var field in item.EnumerateObject())
        {
            if (!allowed.Contains(field.Name)) problems.Error(where, $"ключа {field.Name} здесь быть не может. Возможны: {string.Join(", ", allowed)}");
            else if (Lists.Contains(field.Name))
            {
                if (field.Value.ValueKind != JsonValueKind.Array || field.Value.EnumerateArray().Any(entry => entry.ValueKind != JsonValueKind.Object))
                    problems.Error(where, $"{field.Name} должен быть списком объектов");
            }
            else if (!Sections.Contains(field.Name) && field.Name is not ("loss" or "missing") && field.Value.ValueKind != JsonValueKind.String) problems.Error(where, $"{field.Name} должен быть строкой");
        }
    }

    static readonly string[] RowKeys = ["id", "game", "name", "note"];

    /// <summary>Строка ассета: рядом с id, game, name и note лежат сами свойства.</summary>
    Dictionary<string, JsonElement> MergeRow(Dictionary<string, JsonElement> parent, JsonElement item, string section, string file)
    {
        var where = $"{file}, \"{Text(item, "name") ?? Text(item, "game")}\"";
        foreach (var key in RowKeys)
        {
            if (item.TryGetProperty(key, out var value) && value.ValueKind != JsonValueKind.String) problems.Error(where, $"{key} должен быть строкой");
        }
        return Merge(parent, item.EnumerateObject().Where(field => !RowKeys.Contains(field.Name)), section, where);
    }

    Dictionary<string, JsonElement> Merge(Dictionary<string, JsonElement> parent, JsonElement? own, string section, string where)
    {
        if (own is null) return parent;
        if (own.Value.ValueKind == JsonValueKind.Object) return Merge(parent, own.Value.EnumerateObject(), section, where);
        problems.Error(where, "body и defaults должны быть объектами");
        return parent;
    }

    Dictionary<string, JsonElement> Merge(Dictionary<string, JsonElement> parent, IEnumerable<JsonProperty> own, string section, string where)
    {
        var result = new Dictionary<string, JsonElement>(parent);
        foreach (var field in own)
        {
            var property = Properties[section].FirstOrDefault(item => item.Key == field.Name);
            if (property is null) problems.Error(where, $"нет свойства {field.Name}.{Suggest(field.Name, section)}");
            else if (property.Check(field.Value) is { } problem) problems.Error(where, $"{field.Name} ({property.Name}) = {field.Value.GetRawText()}: {problem}");
            else result[field.Name] = field.Value;
        }
        return result;
    }

    string Suggest(string name, string section)
    {
        var best = Properties[section].Select(item => (item.Key, Distance: Distance(name.ToLowerInvariant(), item.Key.ToLowerInvariant()))).MinBy(item => item.Distance);
        return best.Distance <= 2 ? $" Может быть, {best.Key}?" : " Список свойств в Assets/properties.json";
    }

    static int Distance(string a, string b)
    {
        var row = Enumerable.Range(0, b.Length + 1).ToArray();
        for (var i = 1; i <= a.Length; i++)
        {
            var diagonal = row[0];
            row[0] = i;
            for (var j = 1; j <= b.Length; j++)
                (diagonal, row[j]) = (row[j], Math.Min(Math.Min(row[j], row[j - 1]) + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)));
        }
        return row[^1];
    }

    // Имена и номера строк. Сохранения находят врага и вещь по номеру строки, поэтому порядок закреплён в _lock/rows.json.

    string RowsPath => Path.Combine(root, "_lock", "rows.json");

    void AssignRows()
    {
        using var document = Json.Load(RowsPath);
        foreach (var kind in Kinds)
        {
            var left = assets[kind].ToDictionary(asset => asset.Id);
            var ordered = new List<Asset>();
            foreach (var row in document.RootElement.GetProperty(kind).EnumerateArray())
            {
                var (name, id) = SplitReference(row.GetString() ?? "");
                if (id is null) { problems.Error("_lock/rows.json", $"строка \"{name}\" без GUID"); continue; }
                if (!left.Remove(id.Value, out var asset))
                {
                    problems.Error("_lock/rows.json", $"{name} {id} есть в списке строк, но не найден в Assets. Удалять записи пока нельзя: сдвинутся номера, и сохранения найдут другого врага или вещь");
                    continue;
                }
                if (asset.Game is not null && asset.Game != name) problems.Error(asset.Where, $"в моде эта строка называется \"{name}\". Поле game не меняют, подпись пишут в name");
                asset.RowName = name;
                ordered.Add(asset);
            }
            foreach (var asset in assets[kind].Where(asset => left.ContainsKey(asset.Id)))
            {
                if (asset.Game is not null) problems.Error(asset.Where, "такого имени в моде нет. У нового ассета поля game не бывает: служебное имя создаст сборщик");
                asset.RowName = "our_" + asset.Id.ToString("N")[..12];
                ordered.Add(asset);
                RowsChanged = true;
            }
            // У автора есть одноимённые строки. Их различают закреплённые GUID и номера.
            foreach (var twins in ordered.GroupBy(asset => asset.RowName, StringComparer.OrdinalIgnoreCase).Where(group => group.Count() > 1 && (kind is not ("spells" or "runes" or "armor" or "quick") || group.Any(row => row.Game is null))))
                problems.Error(twins.Last().Where, $"имя {twins.Key} уже занято: {twins.First().Where}");
            assets[kind] = ordered;
        }
    }

    public string RowsText()
    {
        using var document = Json.Load(RowsPath);
        var result = new JsonObject { ["note"] = document.RootElement.GetProperty("note").GetString() };
        foreach (var kind in Kinds) result[kind] = new JsonArray([.. assets[kind].Select(asset => (JsonNode)$"{asset.RowName}{Separator}{asset.Id}")]);
        return result.ToJsonString(Schema.Readable) + "\n";
    }

    public void SaveRows() => File.WriteAllText(RowsPath, RowsText());
}
