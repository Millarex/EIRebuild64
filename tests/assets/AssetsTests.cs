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

    /// <summary>Намеренные отличия от мода: docs/engine/act-1-balance.md. Новая группа правок дописывается сюда. Здоровье меняет общее правило rules/enemies.json.</summary>
    [Fact]
    public void OnlyIntendedValuesDifferFromTheMod()
    {
        var changes = work.AllChanges();
        Assert.NotEmpty(changes);
        // Стартовый кинжал стал слабее, а два сильных разбойника с таким же получили другой, чтобы остаться сильными.
        Assert.All(changes, change => Assert.Matches("^(.+: health |cheat dagger: (damage|durability|shops) |Human Kania Gang DG F(10|105): (weapon|weapon2|drop) )", change));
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

    /// <summary>В файлах врагов лежат числа мода. Здоровье складывается из общего правила, вида и личной поправки, урон выводится из роли.</summary>
    [Fact]
    public void EnemyStrengthComesFromTheRuleTheKindAndTheEnemyItself()
    {
        var (assets, _, output) = work.Build();
        var damage = Lua(output, "EnemyDamage");
        Assert.Equal(53, Health(output, "GoblinF2"));   // 27 × (128% + 0,65% × 17) × 140%
        static decimal Percent(IReadOnlyDictionary<string, string[]> rows, string game) => decimal.Parse(rows[game][0], System.Globalization.CultureInfo.InvariantCulture);
        Assert.InRange(Percent(damage, "GoblinSentryF1"), 220, 235); // сильный: сборка 11 с личной поправкой давала 225
        Assert.InRange(Percent(damage, "GoblinF2"), 140, 155);       // равный
        Assert.Equal(["160"], damage["SnakeF80"]);                   // без роли: 80% × 200% вида
        Assert.Equal(87, Health(output, "SnakeF10"));
        Assert.Equal(117, Health(output, "HROrcMaleF5")); // атака орка это его навык ближнего боя
        Assert.Equal(["80"], damage["HROrcMaleF5"]);
        Assert.Equal(26, EnemyRules.Attack(assets["prefabs"].First(asset => asset.Game == "HROrcMaleF5")));
        Assert.Equal(590, Health(output, "CyclopsA16")); // правило упёрлось в предел 180%

        work.Edit(Goblin, file => Prefab(file, GoblinF3)["ownHealth"] = 50);
        work.Edit("units/snake.json", file => file["defaults"]!["kindDamage"] = 100);
        work.Edit("units/goblin.json", file => Prefab(file, GoblinF3)["ownDamage"] = 50);
        work.Edit("rules/enemies.json", file => file["roles"]![3]!["loss"] = 45);
        work.Edit("rules/enemies.json", file => file["lootNorm"]![0]!["units"] = 4);
        output = work.Build().Output;
        Assert.Equal(30, Health(output, GoblinF3));
        var changed = Lua(output, "EnemyDamage");
        Assert.Equal(["80"], changed["SnakeF80"]);
        Assert.InRange(Percent(changed, "GoblinSentryF1") / Percent(damage, "GoblinSentryF1"), .48m, .56m); // потеря вдвое меньше, урон почти вдвое
        Assert.Equal(["4"], Lua(output, "LootNorm")[GoblinF3]);
    }

    [Theory]
    [InlineData("boss", "роли boss нет в rules/enemies.json")]
    [InlineData("equal", "роль считается до ступени 24")]
    public void WrongRoleIsReported(string role, string expected)
    {
        work.Edit("units/snake.json", file => file["prefabs"]!.AsArray().First(item => (string?)item!["game"] == "SnakeF80")!["role"] = role);
        Assert.Contains(expected, work.Fails());
    }

    [Fact]
    public void EnemyWithAWeaponCanNotHaveARole()
    {
        work.Edit("units/orc-male.json", file => Prefab(file, "HROrcMaleF5")["role"] = "equal");
        Assert.Contains("роль работает только у врага с родным оружием", work.Fails());
    }

    /// <summary>Битые задания: числа Воеводы и Демона остаются как в моде.</summary>
    [Theory]
    [InlineData("Human Gipath NPC Warlord F6")]
    [InlineData("Human Gipath NPC Demon F7")]
    public void BrokenQuestBossesKeepTheNumbersOfTheMod(string game)
    {
        var (_, author, output) = work.Build();
        Assert.Equal(Record(author.Units, 3, game), Record(output.Units, 3, game));
        Assert.DoesNotContain(game, Lua(output, "EnemyDamage").Keys);
    }

    [Theory]
    [InlineData("percent", "-1", "percent: нужно число не меньше нуля")]
    [InlineData("procent", "5", "ключа procent здесь быть не может")]
    public void WrongEnemyRuleIsReported(string key, string value, string expected)
    {
        work.Edit("rules/enemies.json", file => file["health"]![key] = JsonNode.Parse(value));
        Assert.Contains(expected, work.Fails());
    }

    /// <summary>Рамки случайности и слово «Опасность» проверяются на этих числах, поэтому таблица не должна отстать от Assets.</summary>
    [Fact]
    public void EnemyTableOfTheFightTestsMatchesAssets()
    {
        var (assets, _, output) = work.Build();
        var damage = Lua(output, "EnemyDamage");
        var table = Path.Combine(Path.GetDirectoryName(Workspace.Source)!, "tests", "unit", "act1_enemies.inc");
        var rows = File.ReadLines(table).Where(line => line.StartsWith("ENEMY(\"", StringComparison.Ordinal))
            .Select(line => line["ENEMY(".Length..^1].Split(", ").Select(cell => cell.StartsWith('"') ? cell.Trim('"') : cell.TrimEnd('f')).ToArray()).ToArray();
        Assert.True(rows.Length > 30);
        var fearless = System.Text.Encoding.UTF8.GetString(output.Tables).Split("DeathFearExcludedPrototypes = {")[1].Split("\n}")[0];
        double[][] Numbers(string macro, int from) => File.ReadLines(table).Where(line => line.StartsWith(macro + "(", StringComparison.Ordinal))
            .Select(line => line[(macro.Length + 1)..^1].Split(", ").Skip(from).Select(cell => double.Parse(cell.TrimEnd('f'), System.Globalization.CultureInfo.InvariantCulture)).ToArray()).ToArray();
        Assert.Equal(assets.Rules.Roles.Heroes.Select(hero => new[] { (double)hero.Tier, hero.Health, hero.Damage, hero.Armor, hero.Dodge, hero.Period }), Numbers("HERO", 0));
        var expected = rows.Select(row => assets["prefabs"].First(item => item.Game == row[0])).Where(asset => EnemyRules.Role(asset).Length > 0).Distinct();
        Assert.Equal(expected.Select(asset => new[] { asset.Values["tier"].GetDouble(), Math.Round(100 * assets.Rules.Roles.Losses[EnemyRules.Role(asset)]) }), Numbers("ROLE", 1));
        Assert.All(rows, row =>
        {
            float Cell(int index) => float.Parse(row[index], System.Globalization.CultureInfo.InvariantCulture);
            var game = row[0];
            var asset = assets["prefabs"].First(item => item.Game == game);
            Assert.Equal(Health(output, game), Cell(3));
            if (fearless.Contains($"[\"{game}\"] = true", StringComparison.Ordinal)) Assert.Equal(0, Cell(14)); // этот не бежит и при смерти
            // У людей и орков атака и урон складываются в игре из навыка и оружия, их здесь не сверить.
            if (asset.Values["attack"].GetSingle() == 0) return;
            Assert.Equal(asset.Values["attack"].GetSingle(), Cell(7));
            Assert.Equal(asset.Values["defense"].GetSingle(), Cell(8));
            var share = asset.Species!.Values["attackShare"].EnumerateArray().Sum(part => part.GetSingle()); // змея колет и жжёт сразу
            Assert.Equal(asset.Values["damage"][0].GetSingle() * share * float.Parse(damage[game][0], System.Globalization.CultureInfo.InvariantCulture) / 100, Cell(5), 0.02f);
        });
    }

    /// <summary>Парирование и щит в расчёте боя есть у тех и только у тех, кто держит оружие в руках. Числа как в игре: форма × материал, без мастерства.</summary>
    [Fact]
    public void ArmedEnemiesOfTheFightTestsMatchAssets()
    {
        var (assets, _, output) = work.Build();
        var (forms, materials) = (Lua(output, "WeaponProp"), Lua(output, "MaterialProp"));
        var lines = File.ReadAllLines(Path.Combine(Path.GetDirectoryName(Workspace.Source)!, "tests", "unit", "act1_enemies.inc"));
        string[][] Cells(string macro) => lines.Where(line => line.StartsWith(macro + "(\"", StringComparison.Ordinal))
            .Select(line => line[(macro.Length + 1)..^1].Split(", ").Select(cell => cell.Trim('"').TrimEnd('f')).ToArray()).ToArray();
        static float Number(string text) => float.Parse(text, System.Globalization.CultureInfo.InvariantCulture);
        var armed = Cells("ARMED").ToDictionary(row => row[0], row => row.Skip(1).Select(Number).ToArray());
        Assert.NotEmpty(armed);
        var seen = Cells("ENEMY").Select(row => row[0]).Distinct().ToArray();
        Assert.All(armed.Keys, game => Assert.Contains(game, seen));
        Assert.All(seen, game =>
        {
            var asset = assets["prefabs"].First(item => item.Game == game);
            float through = 1, blockChance = 0, block = 0;
            foreach (var slot in new[] { "weapon", "weapon2" })
            {
                if (!asset.Values.TryGetValue(slot, out var item) || item.GetString() is not { Length: > 0 } name) continue;
                var (form, material) = (name.Split('.')[0], name.Split('.')[1].Split('[')[0]);
                float Of(int formColumn, int materialColumn) => Number(forms[form][formColumn]) * Number(materials[material][materialColumn]);
                if (form.Contains("shield", StringComparison.Ordinal)) (blockChance, block) = (Of(0, 2), Of(1, 3));
                else through *= 1 - Of(4, 6) / 100;
            }
            var expected = new[] { 100 * (1 - through), blockChance, block };
            var actual = armed.GetValueOrDefault(game, [0, 0, 0]);
            Assert.All(expected.Zip(actual), pair => Assert.Equal(pair.First, pair.Second, 0.01f));
        });
    }

    [Fact]
    public void QuestRewardGoesToItsOwnTable()
    {
        Assert.Contains("{\"m12_4\",\"instruction weapon.stone battle sword\"},", System.Text.Encoding.UTF8.GetString(work.Build().Output.Tables));
        work.Edit("quests/golden-valley.json", file => file["rewards"]![0]!["blueprint"] = "Меч");
        Assert.Contains("blueprint \"Меч\" никуда не ведёт", work.Fails());
    }

    [Fact]
    public void ItemsDatabaseDiffersOnlyInTheStarterDagger()
    {
        var (_, author, output) = work.Build();
        var ours = new Database(output.Items);
        var theirs = new Database(author.Items);
        for (byte table = 1; table <= 6; table++)
        {
            var name = table == 2 ? "cheat dagger" : "";
            static bool Is(byte[] data, string name) => Tlv.String(Tlv.Read(data).First(field => field.Id == 0).Data) == name;
            Assert.Equal(theirs.Table(table).Select(record => record.Data).Where(data => !Is(data, name)), ours.Table(table).Select(record => record.Data).Where(data => !Is(data, name)));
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
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["health"] = 77);
        Assert.Equal(["GoblinF3: health (Здоровье) 30 -> 153"], work.Changes()); // 77 × 142,3% × 140%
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
        work.Edit(Goblin, file => Prefab(file, GoblinF3)["health"] = 77);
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
