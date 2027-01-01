using System.Text.Json.Nodes;

namespace EIRebuild64.AssetToolbox.Tests;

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
    public void MagicRoundTrips()
    {
        var (assets, author, output) = work.Build();
        Assert.Equal(64, assets["spells"].Count);
        Assert.Equal(87, assets["runes"].Count);
        Assert.Equal(author.Spells, output.Spells);
    }

    [Fact]
    public void RepositoryAssetsAreCorrectAndCommitted()
    {
        var (assets, _, _) = work.Build();
        Assert.False(assets.RowsChanged, "Запустите build и сохраните Assets/_lock/rows.json");
        Assert.Equal(File.ReadAllText(Path.Combine(work.Assets, "_lock", "rows.json")), assets.RowsText());
        foreach (var (file, text) in Schema.Files(assets.Properties)) Assert.Equal(text, File.ReadAllText(Path.Combine(work.Assets, "_schema", file)));
    }

    /// <summary>Намеренные отличия от мода: docs/engine/act-1-balance.md. Новая группа правок дописывается сюда. Здоровье меняет общее правило rules/enemies.json.</summary>
    [Fact]
    public void OnlyIntendedValuesDifferFromTheMod()
    {
        var changes = work.AllChanges();
        Assert.NotEmpty(changes);
        // Стартовый кинжал стал слабее, а два сильных разбойника с таким же получили другой, чтобы остаться сильными.
        // Луки и арбалеты бьют на 15% слабее. Враги из слоёв получают свои вещи, добычу и удар, остальные только общее здоровье.
        var layered = work.Build().Assets["prefabs"].Where(asset => asset.Layered).Select(asset => asset.RowName).ToHashSet();
        Assert.All(changes, change => Assert.True(
            System.Text.RegularExpressions.Regex.IsMatch(change, "^(.+: health |cheat dagger: (damage|durability|shops) |[^:]*bow[^:]*: damage |Human Kania Gang DG F(10|105): (weapon|weapon2|drop) )")
            || layered.Contains(change.Split(": ")[0]) && System.Text.RegularExpressions.Regex.IsMatch(change, "^[^:]+: (damage|drop|weapon|weapon2|wears|attackRange|attackCost|strength) "), change));
    }

    [Fact]
    public void LootNormReachesEveryPrefab()
    {
        var (assets, _, output) = work.Build();
        var rows = LuaTables.Rows(System.Text.Encoding.UTF8.GetString(output.Tables), "LootNorm");
        Assert.Equal(assets["prefabs"].Count, rows.Count);
        Assert.Equal(["3"], rows["GoblinF3"]);
        Assert.Equal(["10"], rows["GoblinF13"]);
        // Битые задания не трогаем: с Воеводы и Демона падает всё, как в моде.
        Assert.Equal(["0"], rows["Human Gipath NPC Warlord F6"]);
        Assert.Equal(["0"], rows["Human Gipath NPC Demon F7"]);
    }

    static Dictionary<string, string[]> Lua(BuildOutput output, string table) => LuaTables.Rows(System.Text.Encoding.UTF8.GetString(output.Tables), table);

    static float Health(BuildOutput output, string game) =>
        BitConverter.ToSingle(Tlv.Read(Record(output.Units, 3, game)).First(field => field.Id == 9).Data);

    /// <summary>Враг, который ещё не собран из слоёв: в файле числа мода, а здоровье и урон складываются из общего правила, вида, личной поправки и раздела waiting.</summary>
    [Fact]
    public void EnemyThatWaitsGetsItsStrengthFromTheRules()
    {
        var (_, _, output) = work.Build();
        Assert.Equal(["136"], Lua(output, "EnemyDamage")["SnakeF80"]); // 80% × 200% вида × 85%
        Assert.Equal(257, Health(output, "SnakeF80"));                 // 143 × 180% (предел правила) × 125% × 80%
        Assert.Equal(["68"], Lua(output, "EnemyDamage")["CyclopsA16"]);
        Assert.Equal(472, Health(output, "CyclopsA16"));

        work.Edit("units/snake.json", file => file["defaults"]!["kindDamage"] = 100);
        work.Edit("rules/enemies.json", file => file["waiting"]!["health"] = 100);
        work.Edit("rules/enemies.json", file => file["lootNorm"]![0]!["units"] = 4);
        output = work.Build().Output;
        Assert.Equal(["68"], Lua(output, "EnemyDamage")["SnakeF80"]);
        Assert.Equal(590, Health(output, "CyclopsA16"));
        Assert.Equal(["4"], Lua(output, "LootNorm")[GoblinF3]);
    }

    /// <summary>Собранный враг бьёт ровно тем, что записано: множителя урона у него нет, движок узнаёт его по таблице LayeredEnemies.</summary>
    [Fact]
    public void LayeredEnemyHasNoMultipliers()
    {
        var (assets, _, output) = work.Build();
        var layered = assets["prefabs"].Where(asset => asset.Layered).Select(asset => asset.RowName).ToHashSet();
        Assert.True(layered.Count > 250);
        Assert.Equal(layered, Lua(output, "LayeredEnemies").Keys.ToHashSet());
        Assert.Empty(Lua(output, "EnemyDamage").Keys.Intersect(layered));
        Assert.Equal(48, Health(output, "GoblinF2")); // 48,8 здоровья героя × 70% × 140% вида
        Assert.Equal(["Human Gipath NPC Warlord F6", "Human Gipath NPC Demon F7"], new[] { "Human Gipath NPC Warlord F6", "Human Gipath NPC Demon F7" }.Except(layered));
    }

    /// <summary>Чары нельзя потерять при переделке врага.</summary>
    [Fact]
    public void EnchantedEnemiesOfTheModStayEnchanted()
    {
        var (_, author, output) = work.Build();
        static HashSet<string> Enchanted(byte[] units) => [.. new Database(units).Table(3)
            .Where(record => System.Text.Encoding.Latin1.GetString(record.Data).Contains("[") && System.Text.RegularExpressions.Regex.IsMatch(System.Text.Encoding.Latin1.GetString(record.Data), @"\[\w+\{"))
            .Select(record => Tlv.String(Tlv.Read(record.Data).First(field => field.Id == 0).Data))];
        var before = Enchanted(author.Units);
        Assert.True(before.Count > 300, $"{before.Count}");
        Assert.Equal(before.Order(), Enchanted(output.Units).Order());
    }

    /// <summary>Битые задания: числа и вещи Воеводы и Демона остаются как в моде, waiting только возвращает бою то, что раньше давала герою нормальная сложность.</summary>
    [Theory]
    [InlineData("Human Gipath NPC Warlord F6")]
    [InlineData("Human Gipath NPC Demon F7")]
    public void BrokenQuestBossesKeepTheNumbersOfTheMod(string game)
    {
        var (_, author, output) = work.Build();
        static List<(byte Id, string Data)> Fields(byte[] units, string game) => [.. Tlv.Read(Record(units, 3, game)).Where(field => field.Id != 9).Select(field => (field.Id, Convert.ToHexString(field.Data)))];
        Assert.Equal(Fields(author.Units, game), Fields(output.Units, game));
        var health = BitConverter.ToSingle(Tlv.Read(Record(author.Units, 3, game)).First(field => field.Id == 9).Data);
        Assert.Equal(MathF.Round(health * .8f), Health(output, game));
        Assert.Equal(["85"], Lua(output, "EnemyDamage")[game]);
    }

    [Theory]
    [InlineData("percent", "-1", "percent: нужно число не меньше нуля")]
    [InlineData("procent", "5", "ключа procent здесь быть не может")]
    public void WrongEnemyRuleIsReported(string key, string value, string expected)
    {
        work.Edit("rules/enemies.json", file => file["health"]![key] = JsonNode.Parse(value));
        Assert.Contains(expected, work.Fails());
    }

    /// <summary>
    /// Рамки случайности и слово «Опасность» проверяются на врагах из tests/unit/act1_enemies.inc, поэтому таблица не должна отстать от Assets.
    /// Врагов из слоёв пишет сам сборщик: после правки чисел запустите этот тест с EI_UPDATE_TABLES=1, он перепишет их строки. Подпись, заход и бег остаются из файла.
    /// </summary>
    [Fact]
    public void EnemyTableOfTheFightTestsMatchesAssets()
    {
        var (assets, author, output) = work.Build();
        var damage = Lua(output, "EnemyDamage");
        var path = Path.Combine(Path.GetDirectoryName(Workspace.Source)!, "tests", "unit", "act1_enemies.inc");
        var old = File.ReadAllLines(path);
        var fresh = new AssetSet(work.Assets, new Problems()); // после сборки враги уже превращены в готовые числа
        var layers = new EnemyLayers(fresh, new ItemCatalog(fresh, author.Items));
        static string Short(double value) => Math.Round(value, 2).ToString("0.##", System.Globalization.CultureInfo.InvariantCulture) is var text && text.Contains('.') ? text + "f" : text;
        static string Row(string macro, params object[] cells) => $"{macro}({string.Join(", ", cells.Select(cell => cell is string text ? text : Short(Convert.ToDouble(cell))))})";
        List<string> enemies = [], armed = [], roles = [];
        foreach (var line in old.Where(line => line.StartsWith("ENEMY(\"", StringComparison.Ordinal)))
        {
            var cells = line["ENEMY(".Length..^1].Split(", ");
            var game = cells[0].Trim('"');
            var asset = fresh["prefabs"].First(item => item.Game == game);
            if (!asset.Layered)
            {
                // Этот враг ждёт своей очереди: сверяем здоровье и урон, остальное из мода.
                float Cell(int index) => float.Parse(cells[index].TrimEnd('f'), System.Globalization.CultureInfo.InvariantCulture);
                Assert.Equal(Health(output, game), Cell(3));
                Assert.Equal(asset.Values["damage"][0].GetSingle() * float.Parse(damage[game][0], System.Globalization.CultureInfo.InvariantCulture) / 100, Cell(5), 0.02f);
                enemies.Add(line);
                continue;
            }
            var body = layers.Assemble(asset, Outfit.Of(asset), EnemyRules.Role(asset), asset.Values["kindHealth"].GetDouble()).Body;
            // Боец в DangerTests.cpp проще: один тип урона и одна броня на всё тело, средняя по частям против колющего.
            double[] parts = [.1, .35, .1, .1, .2, .15];
            var armor = parts.Select((share, part) => share * body.Armor[part, 0]).Sum();
            enemies.Add(Row("ENEMY", cells[0], cells[1], cells[2], body.Health, body.Period, body.Low * body.Share.Sum(), body.High * body.Share.Sum(), body.Accuracy, body.Dodge, armor,
                body.CritChance, body.CritPower, Array.IndexOf(body.Share, body.Share.Max()), cells[13], 100 * body.Fear));
            if (body.Parry + body.BlockChance > 0) armed.Add(Row("ARMED", cells[0], body.Parry, body.BlockChance, body.Block));
            var loss = fresh.Rules.Roles.Losses[EnemyRules.Role(asset)];
            if (double.IsFinite(loss)) roles.Add(Row("ROLE", cells[0], asset.Values["tier"].GetDouble(), Math.Round(100 * loss)));
        }
        Assert.True(enemies.Count > 30);
        var heroes = assets.Rules.Roles.Heroes.Select(hero => Row("HERO", (double)hero.Tier, hero.Health, hero.Damage, hero.Armor, hero.Dodge, hero.Period));
        string[] expected = [.. old.Where(line => line.StartsWith("//", StringComparison.Ordinal)), .. enemies, .. armed.Distinct(), .. roles.Distinct(), .. heroes];
        if (Environment.GetEnvironmentVariable("EI_UPDATE_TABLES") == "1") File.WriteAllText(path, string.Join('\n', expected) + "\n");
        else Assert.Equal(expected, old);
    }

    [Fact]
    public void QuestRewardGoesToItsOwnTable()
    {
        Assert.Contains("{\"m12_4\",\"instruction weapon.stone battle sword\"},", System.Text.Encoding.UTF8.GetString(work.Build().Output.Tables));
        work.Edit("quests/golden-valley.json", file => file["rewards"]![0]!["blueprint"] = "Меч");
        Assert.Contains("blueprint \"Меч\" никуда не ведёт", work.Fails());
    }

    [Fact]
    public void ItemsDatabaseDiffersOnlyInTheStarterDaggerAndTheBows()
    {
        var (_, author, output) = work.Build();
        var ours = new Database(output.Items);
        var theirs = new Database(author.Items);
        for (byte table = 1; table <= 6; table++)
        {
            static string Name(byte[] data) => Tlv.String(Tlv.Read(data).First(field => field.Id == 0).Data);
            var changed = theirs.Table(table).Zip(ours.Table(table)).Where(pair => !pair.First.Data.AsSpan().SequenceEqual(pair.Second.Data)).Select(pair => Name(pair.Second.Data));
            Assert.Equal(theirs.Table(table).Count(), ours.Table(table).Count());
            Assert.All(changed, name => Assert.True(table == 2 && (name == "cheat dagger" || name.Contains("bow", StringComparison.Ordinal)), name));
        }
    }

    [Fact]
    public void MasteryIsMaterialPlusBlueprint()
    {
        var text = System.Text.Encoding.UTF8.GetString(work.Build().Output.Tables);
        var materials = LuaTables.Rows(text, "MaterialMastery");
        var forms = LuaTables.Rows(text, "WeaponMastery");
        int Mastery(string form, string material) => int.Parse(forms[form][0]) + int.Parse(materials[material][0]);
        Assert.Equal(20, Mastery("bone short bow", "decayed bones"));
        Assert.Equal(15, Mastery("cheat dagger", "bronze"));
        Assert.Equal(45, Mastery("axe", "malachite"));
        Assert.Equal(120, Mastery("2h metal battle sword", "astral metall"));
    }

    /// <summary>Забытое поле дало бы оружие, которое ничего не просит.</summary>
    /// <summary>Утверждённая шкала чертежей по видам оружия (typeId). Другое число можно дать только явно, списком ниже.</summary>
    [Fact]
    public void EveryWeaponFormAsksForTheMasteryOfItsKind()
    {
        var (assets, _, output) = work.Build();
        var rows = LuaTables.Rows(System.Text.Encoding.UTF8.GetString(output.Tables), "WeaponMastery");
        var scale = new Dictionary<int, int[]>
        {
            [0] = [5, 10], [1] = [5, 10], [2] = [0], [3] = [0, 5], [4] = [10], [5] = [15], [6] = [15], [9] = [0],
            [10] = [15], [11] = [5], [12] = [15], [13] = [15], [14] = [15], [15] = [15],
        };
        var exceptions = new Dictionary<string, int> { ["cheat dagger"] = -25 };
        Assert.All(assets["weapons"], asset =>
        {
            var mastery = int.Parse(rows[asset.Game!][0]); // то же число читает движок, один расчёт для карточки, боя и окна героя
            Assert.Equal(asset.Values["mastery"].GetInt32(), mastery);
            if (exceptions.TryGetValue(asset.Game!, out var special)) Assert.Equal(special, mastery);
            else Assert.Contains(mastery, scale[asset.Values["typeId"].GetInt32()]);
        });
    }

    /// <summary>Новая группа оружия без мастерства не должна молча получить ноль.</summary>
    [Theory]
    [InlineData("items/weapons.json")]
    [InlineData("items/materials.json")]
    public void ForgottenMasteryIsReported(string file)
    {
        work.Edit(file, json => json["groups"]!.AsArray().First(group => group!["defaults"]!["mastery"] is not null)!["defaults"]!.AsObject().Remove("mastery"));
        Assert.Contains("не задано mastery", work.Fails());
    }

    [Fact]
    public void EveryWeaponMaterialAsksForMastery()
    {
        var (assets, _, _) = work.Build();
        Assert.All(assets["materials"], asset => Assert.Equal(asset.Values["damage"].GetDouble() > 0, asset.Values["mastery"].GetInt32() > 0));
    }

    // Слои и запись.

    [Fact]
    public void PrefabValueChangesOnlyThatPrefab()
    {
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["ownHealth"] = 50);
        Assert.Equal(["GoblinF3: health (Здоровье) 30 -> 24"], work.Changes()); // половина от 48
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
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["intelligence"] = 77);
        Assert.Equal(["GoblinF3: intelligence (Интеллект) 13 -> 77"], work.Changes());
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
        work.Edit(Goblin, file => Prefab(file, GoblinF3).Remove("power"));
        Assert.Contains("(GoblinF3): не задано power", work.Fails());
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
        Assert.Contains("{\"zone1\",1356,\"granite\",3},", text);
        Assert.Contains("{\"zone3obr\",590,\"silicon\",2},", text);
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
        Assert.Equal(before.Length + BuildOutput.Names.Length + 1, Files().Length);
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
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["ownHealth"] = 50);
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
