using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace EIRebuild64.AssetToolbox;

/// <summary>JSON-схемы для подсказок и проверки в редакторе. Делаются из properties.json.</summary>
public static class Schema
{
    public static readonly JsonSerializerOptions Readable = new() { WriteIndented = true, NewLine = "\n", Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping };

    public static IEnumerable<(string File, string Text)> Files(PropertyTable properties)
    {
        JsonObject Body() => Object(null, Values(properties["body"]));
        JsonObject Defaults() => Object(null, Values(properties["units"]));
        JsonObject Row(string section) => Object(["id"], [.. Card(), .. Values(properties[section])]);
        JsonObject List(JsonObject item) => new() { ["type"] = "array", ["items"] = item };
        JsonObject Reference(string target) => new() { ["type"] = "string", ["pattern"] = @"^.+ \| [0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$", ["description"] = $"Ссылка на {target}: подпись | GUID" };

        yield return File("species.json", Object(["id", "extends", "body", "defaults"], [("$schema", Text("Схема")), .. Card(), ("extends", Reference("основу")), ("body", Body()), ("defaults", Defaults()),
            ("variants", List(Object(["name", "prefabs"], [("name", Text("Подпись типа")), ("note", Text("Пояснение")), ("defaults", Defaults()), ("prefabs", List(Row("units")))]))),
            ("prefabs", List(Row("units")))]));
        yield return File("bases.json", Object(["bases"], [("$schema", Text("Схема")), ("note", Text("Пояснение")),
            ("bases", List(Object(["id", "name"], [("id", Id()), ("name", Text("Подпись")), ("note", Text("Пояснение")), ("extends", Reference("основу")), ("body", Body()), ("defaults", Defaults())])))]));
        foreach (var section in PropertyTable.RowSections)
        {
            yield return File(section + ".json", Object(["defaults", "groups"], [("$schema", Text("Схема")), ("note", Text("Пояснение")), ("defaults", Object(null, Values(properties[section]))),
                ("groups", List(Object(["name", "items"], [("name", Text("Подпись группы")), ("note", Text("Пояснение")), ("defaults", Object(null, Values(properties[section]))), ("items", List(Row(section)))])))]));
        }
        JsonObject Whole(string description, int maximum) => new() { ["type"] = "integer", ["minimum"] = 1, ["maximum"] = maximum, ["description"] = description };
        yield return File("veins.json", Object(["name", "veins"], [("$schema", Text("Схема")), ("name", Text("Название локации")), ("note", Text("Пояснение")),
            ("veins", List(Object(["object", "material", "amount"], [("object", Whole("Номер камня на карте", int.MaxValue)), ("material", Reference("материал")),
                ("amount", Whole("Сколько единиц материала даёт жила", AssetSet.VeinAmountLimit)), ("note", Text("Пояснение, например координаты"))])))]));
        JsonObject Number(string description) => new() { ["type"] = "number", ["minimum"] = 0, ["description"] = description };
        yield return File("enemies.json", Object(["health", "damage", "waiting", "lootNorm", "roles", "heroes", "layers", "factions", "models"], [("$schema", Text("Схема")), ("note", Text("Пояснение")),
            ("health", Object(["percent", "perAttack", "limit"], [("percent", Number("Здоровье всех врагов, процент от записанного у префаба")),
                ("perAttack", Number("Сколько процентов добавляет каждая единица атаки врага")), ("limit", Number("Выше этого процента правило не поднимает"))])),
            ("damage", Object(["percent"], [("percent", Number("Урон врагов, записанных с health, процент от мода"))])),
            ("waiting", Object(["health", "damage"], [("health", Number("Здоровье врага, который ещё не собран из слоёв, процент поверх остальных правил")), ("damage", Number("Его урон, процент поверх остальных правил"))])),
            ("lootNorm", List(Object(["fromTier", "units"], [("fromTier", Number("С какой ступени врага")), ("units", Number("Норма добычи, единиц материала"))]))),
            ("roles", List(Object(["key", "name"], [("key", Text("Имя роли, его пишут в поле role у врага")), ("name", Text("Подпись")),
                ("loss", Number("Сколько процентов здоровья враг в среднем снимает у героя своей ступени. Без loss враг не по силам, подгонять его не надо"))]))),
            ("heroes", List(Object(["tier", "health", "damage", "armor", "dodge", "period"], [("tier", Number("Ступень врага, с которым герой дерётся на равных")), ("health", Number("Здоровье героя")),
                ("damage", Number("Средний урон удара до брони, с материалом и силой, на нормальной сложности")), ("armor", Number("Броня")), ("dodge", Number("Уворот, процент")), ("period", Number("Тиков на удар, в секунде их 15"))]))),
            ("layers", Object(["health", "fist", "tolerance", "leastBlows"], [("health", Number("Здоровье голого врага, процент от героя его ступени")),
                ("fist", Number("Урон кулака, если у гуманоида нет ни оружия, ни своего урона")), ("tolerance", Number("На сколько пунктов потеря может разойтись с ролью без предупреждения")), ("leastBlows", Number("Предупреждать, если враг умирает быстрее, ударов"))])),
            ("factions", List(Object(["name"], [("name", Text("Имя, его пишут в поле faction у врага. Кто с кем враждует, решает сторона на карте, а не фракция")), ("note", Text("Пояснение"))]))),
            ("models", List(Object(["model", "missing"], [("model", Text("Имя модели из body.model")), ("missing", new JsonObject { ["type"] = "array", ["items"] = Text("Место или класс оружия и номер детали") })])))]));
        yield return File("quest.json", Object(["name", "rewards"], [("$schema", Text("Схема")), ("name", Text("Название задания")), ("note", Text("Пояснение")),
            ("rewards", List(Object(["briefing", "blueprint"], [("briefing", Text("Разговор, после которого дают награду, имя из скриптов мода")), ("blueprint", Reference("оружие, чертёж которого дают")), ("note", Text("Пояснение"))])))]));
    }

    static (string, string) File(string name, JsonObject schema)
    {
        var root = new JsonObject { ["$schema"] = "https://json-schema.org/draft/2020-12/schema", ["$comment"] = "Делает сборщик из properties.json, руками не правим." };
        foreach (var (key, value) in schema.ToArray()) { schema.Remove(key); root[key] = value; }
        return (name, root.ToJsonString(Readable) + "\n");
    }

    static JsonObject Id() => new() { ["type"] = "string", ["format"] = "uuid", ["description"] = "Постоянный GUID. У копии должен быть новый" };
    static JsonObject Text(string description) => new() { ["type"] = "string", ["description"] = description };

    static (string, JsonNode)[] Card() => [("id", Id()), ("game", Text("Имя в исходном моде. У нового ассета его нет")), ("name", Text("Подпись по-русски")), ("note", Text("Пояснение"))];

    static JsonObject Object(string[]? required, params (string Key, JsonNode Value)[] properties)
    {
        var result = new JsonObject { ["type"] = "object", ["additionalProperties"] = false };
        if (required is not null) result["required"] = new JsonArray([.. required.Select(key => (JsonNode)key)]);
        result["properties"] = new JsonObject(properties.Select(item => KeyValuePair.Create(item.Key, (JsonNode?)item.Value)));
        return result;
    }

    static (string, JsonNode)[] Values(IEnumerable<Property> properties) => [.. properties.Select(property =>
    {
        var value = Value(property);
        value["description"] = $"{property.Group}. {property.Name}{(property.Unit.Length > 0 ? $", {property.Unit}" : "")}";
        return (property.Key, (JsonNode)value);
    })];

    static JsonObject Value(Property property)
    {
        if (property.Array is { } array) return Numbers(array.Item == "float" ? "number" : "integer", array.Count);
        return property.Type switch
        {
            "bool" or "row" or "member" => new() { ["type"] = "boolean" },
            "string" => new() { ["type"] = "string" },
            "code" => new() { ["type"] = "string", ["maxLength"] = 3 },
            "codes" => new() { ["type"] = "array", ["items"] = new JsonObject { ["type"] = "string", ["maxLength"] = 3 } },
            "strings" => new() { ["type"] = "array", ["items"] = new JsonObject { ["type"] = "string" } },
            "bits" or "acts" => Numbers("integer", null),
            "rowValues" => Numbers("number", null),
            "range" => Numbers("number", 2),
            "uint" => new() { ["type"] = "integer", ["minimum"] = 0 },
            "int" => new() { ["type"] = "integer" },
            _ => new() { ["type"] = "number" },
        };
    }

    static JsonObject Numbers(string type, int? count)
    {
        var result = new JsonObject { ["type"] = "array", ["items"] = new JsonObject { ["type"] = type } };
        if (count is not null) { result["minItems"] = count; result["maxItems"] = count; }
        return result;
    }
}
