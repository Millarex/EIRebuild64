using System.Text.Json.Nodes;

namespace EIRebuild64.Assets.Tests;

public sealed class AssetsTests : IDisposable
{
    const string Goblin = "units/goblin.json", GoblinF3 = "GoblinF3";
    readonly Workspace work = new();
    public void Dispose() => work.Dispose();

    static JsonObject Prefab(JsonNode species, string game) =>
        species["variants"]!.AsArray().SelectMany(variant => variant!["prefabs"]!.AsArray()).Select(item => item!.AsObject()).First(item => (string?)item["game"] == game);

    static byte[] Record(byte[] file, byte table, string name) =>
        new Database(file).Table(table).First(record => Tlv.String(Tlv.Read(record.Data).First(field => field.Id == 0).Data) == name).Data;

    // Сами данные репозитория.

    [Fact]
    public void RepositoryAssetsAreCorrectAndCommitted()
    {
        var (assets, _, _) = work.Build();
        Assert.False(assets.RowsChanged, "Запустите build и сохраните Assets/_lock/rows.json");
        Assert.Equal(File.ReadAllText(Path.Combine(work.Assets, "_lock", "rows.json")), assets.RowsText());
        foreach (var (file, text) in Schema.Files(assets.Properties)) Assert.Equal(text, File.ReadAllText(Path.Combine(work.Assets, "_schema", file)));
    }

    /// <summary>Сейчас числа те же, что у автора. Когда начнём их менять, этот тест уступит место списку намеренных отличий.</summary>
    [Fact]
    public void ValuesAreTheSameAsInTheMod() => Assert.Empty(work.Changes());

    [Fact]
    public void ItemsDatabaseIsByteIdentical()
    {
        var (_, author, output) = work.Build();
        Assert.Equal(author.Items, output.Items);
    }

    // Слои и запись.

    [Fact]
    public void PrefabValueChangesOnlyThatPrefab()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["health"] = 42);
        Assert.Equal(["GoblinF3: health (Здоровье) 30 -> 42"], work.Changes());
    }

    [Fact]
    public void SpeciesValueReachesEveryPrefabThatDoesNotOverrideIt()
    {
        work.Edit("units/snake.json", file => file["defaults"]!["skillTame"] = 55);
        var changes = work.Changes();
        Assert.Equal(8, changes.Count);
        Assert.All(changes, change => Assert.StartsWith("Snake", change));
    }

    [Fact]
    public void LuaValueGoesToTheTable()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["strength"] = 77);
        Assert.Equal(["GoblinF3: strength (Сила) 18 -> 77"], work.Changes());
        work.Edit("items/materials.json", file => file["groups"]![0]!["items"]![0]!["hasExtra"] = false);
        Assert.Contains(work.Changes(), change => change.EndsWith("строка в MaterialProp пропала"));
    }

    [Fact]
    public void NewPrefabGetsGeneratedNameAndLastRow()
    {
        work.Edit(Goblin, file =>
        {
            var copy = Prefab(file, GoblinF3).DeepClone().AsObject();
            copy.Remove("game");
            copy["id"] = "0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d";
            file["prefabs"]!.AsArray().Insert(0, copy);
        });
        var (assets, author, output) = work.Build();
        Assert.True(assets.RowsChanged);
        var names = new Database(output.Units).Names(3).ToArray();
        Assert.Equal("our_0a1b2c3d4e5f", names[^1]);
        Assert.Equal(new Database(author.Units).Names(3), names[..^1]);
        Assert.Contains("{\"our_0a1b2c3d4e5f\",3601,", System.Text.Encoding.UTF8.GetString(output.Tables));

        assets.SaveRows();
        Assert.False(work.Build().Assets.RowsChanged);
    }

    [Fact]
    public void RenamingTheLabelChangesNothingInTheGame()
    {
        work.Edit(Goblin, file => file["name"] = "Зелёный вредитель");
        Assert.Empty(work.Changes());
    }

    // Ошибки останавливают сборку.

    [Fact]
    public void UnknownPropertyIsReportedWithSuggestion()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["healt"] = 1);
        Assert.Contains("нет свойства healt. Может быть, health?", work.Fails());
    }

    [Fact]
    public void MissingValueIsReported()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3).Remove("health"));
        Assert.Contains("(GoblinF3): не задано health", work.Fails());
    }

    [Theory]
    [InlineData("health", "\"много\"", "нужно число")]
    [InlineData("tier", "-1", "нужно целое число не меньше нуля")]
    [InlineData("damage", "[5, 3]", "первое число больше второго")]
    [InlineData("damage", "[5]", "нужна пара чисел")]
    [InlineData("drop", "[\"stone spear.gold bar\"]", "материала \"gold bar\" нет в базе")]
    [InlineData("weapon", "\"laser.steel\"", "вещи \"laser\" нет в базе")]
    public void WrongValueIsReported(string key, string value, string expected)
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)[key] = JsonNode.Parse(value));
        Assert.Contains(expected, work.Fails());
    }

    [Fact]
    public void DuplicateGuidIsReported()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["id"] = (string?)Prefab(file, "GoblinF4")["id"]);
        Assert.Contains("уже занят", work.Fails());
    }

    [Fact]
    public void RemovedRecordIsReported()
    {
        work.Edit(Goblin, file => file["prefabs"]!.AsArray().RemoveAt(0));
        Assert.Contains("Удалять записи пока нельзя", work.Fails());
    }

    [Fact]
    public void ChangedModNameIsReported()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["game"] = "GoblinF33");
        Assert.Contains("в моде эта строка называется \"GoblinF3\"", work.Fails());
    }

    [Fact]
    public void BrokenParentIsReported()
    {
        work.Edit(Goblin, file => file["extends"] = "Монстр | 00000000-0000-4000-8000-000000000000");
        Assert.Contains("никуда не ведёт", work.Fails());
    }

    [Fact]
    public void BrokenJsonIsReportedWithLine()
    {
        File.WriteAllText(Path.Combine(work.Assets, Goblin), "{\n  \"id\": \n}");
        Assert.Contains("goblin.json, строка 3", work.Fails());
    }

    // Рудные жилы.

    const string Veins = "maps/zone1/veins.json";

    [Fact]
    public void VeinsGoToTheirOwnTable()
    {
        var (_, author, output) = work.Build();
        var text = System.Text.Encoding.UTF8.GetString(output.Tables);
        Assert.DoesNotContain("MineralVeins", author.TablesText);
        Assert.Contains("MineralVeins = {", text);
        Assert.Contains("{\"zone1\",1356,\"granite\",4},", text);
        Assert.Contains("{\"zone3obr\",590,\"silicon\",3},", text);
    }

    [Theory]
    [InlineData("object", "0", "камень 0: object: нужно целое число от 1")]
    [InlineData("amount", "2.5", "amount: нужно целое число от 1 до 99")]
    [InlineData("amount", "100", "amount: нужно целое число от 1 до 99")]
    [InlineData("material", "\"Гранит\"", "material \"Гранит\" никуда не ведёт")]
    [InlineData("yield", "4", "ключа yield здесь быть не может")]
    public void WrongVeinIsReported(string key, string value, string expected)
    {
        work.Edit(Veins, file => file["veins"]![0]![key] = JsonNode.Parse(value));
        Assert.Contains(expected, work.Fails());
    }

    [Fact]
    public void RepeatedVeinIsReported()
    {
        work.Edit(Veins, file => file["veins"]!.AsArray().Add(file["veins"]![0]!.DeepClone()));
        Assert.Contains("этот камень уже записан выше", work.Fails());
    }

    // Формат базы.

    [Theory]
    [InlineData(0)]
    [InlineData(127)]
    [InlineData(128)]
    [InlineData(70000)]
    public void NodeSurvivesRoundTrip(int length)
    {
        var data = Enumerable.Range(0, length).Select(i => (byte)i).ToArray();
        var node = Assert.Single(Tlv.Read(Tlv.Write([(7, data)])));
        Assert.Equal((byte)7, node.Id);
        Assert.Equal(data, node.Data);
    }

    // Установка в мод.

    [Fact]
    public void InstallAndRemoveLeaveTheModAsItWas()
    {
        var mod = work.CreateMod();
        var before = Files();
        var (_, author, output) = work.Build();
        mod.Install(output, author);
        mod.Install(output, author);
        Assert.Equal(output.Units, File.ReadAllBytes(Path.Combine(work.Mod, "units.udb")));
        Assert.Equal(before.Length + 4, Files().Length);
        Assert.True(mod.Remove());
        Assert.Equal(before, Files());
        Assert.False(mod.Remove());

        string[] Files() => [.. Directory.EnumerateFiles(work.Mod, "*", SearchOption.AllDirectories).Order().Select(path => path + Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(path))))];
    }

    [Fact]
    public void NewBuildReplacesOurPreviousOne()
    {
        var mod = work.CreateMod();
        var first = work.Build();
        mod.Install(first.Output, first.Author);
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["health"] = 42);
        var second = work.Build();
        mod.Install(second.Output, second.Author);
        Assert.NotEqual(Record(first.Output.Units, 3, GoblinF3), Record(File.ReadAllBytes(Path.Combine(work.Mod, "units.udb")), 3, GoblinF3));
        Assert.True(mod.Remove());
    }

    [Fact]
    public void OtherVersionOfTheModIsNotTouched()
    {
        var mod = work.CreateMod([1, 2, 3]);
        var (_, author, output) = work.Build();
        Assert.Contains("units.udb в res/database.res", Assert.Throws<AssetException>(() => mod.Install(output, author)).Message);
        Assert.False(File.Exists(Path.Combine(work.Mod, "units.udb")));
    }

    [Fact]
    public void ForeignFilesAreNotReplacedOrDeleted()
    {
        var mod = work.CreateMod();
        var path = Path.Combine(work.Mod, "units.udb");
        File.WriteAllText(path, "чужой");
        var (_, author, output) = work.Build();
        Assert.Throws<AssetException>(() => mod.Install(output, author));
        Assert.Throws<AssetException>(() => mod.Remove());
        Assert.Equal("чужой", File.ReadAllText(path));
        Assert.False(File.Exists(Path.Combine(work.Mod, "items.idb")));
    }
}
