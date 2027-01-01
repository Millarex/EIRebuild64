using System.Globalization;
using System.Text.Json.Nodes;

namespace EIRebuild64.AssetToolbox.Tests;

/// <summary>Враг из слоёв, карточка и подбор вещей: tools/AssetToolbox/docs/enemies.md.</summary>
public sealed class EnemyLayersTests : IDisposable
{
    const string Orcs = "units/orc-male.json", Haru = "HROrcMaleF5", Goblins = "units/goblin.json", GoblinF3 = "GoblinF3";
    static readonly string[] Fur = ["vlfsh.wolf hide", "vlfgl.wolf hide", "vlfbt.wolf hide", "vlfpt.wolf hide", "mfh.wolf hide", "lfp1.wolf hide", "lfl1.wolf hide"];
    readonly Workspace work = new();
    public void Dispose() => work.Dispose();

    void EditPrefab(string file, string game, Action<JsonObject> change) => work.Edit(file, species =>
    {
        var all = species["variants"]!.AsArray().SelectMany(variant => variant!["prefabs"]!.AsArray()).Concat(species["prefabs"]?.AsArray() ?? []);
        change(all.Select(item => item!.AsObject()).First(item => (string?)item["game"] == game));
    });

    /// <summary>Орк из примера в документе: в шкурах, с дубиной.</summary>
    void LayeredOrc(Action<JsonObject>? change = null) => EditPrefab(Orcs, Haru, orc =>
    {
        orc["wears"] = new JsonArray([.. Fur.Select(name => (JsonNode)name)]);
        orc["role"] = "equal";
        orc["kindHealth"] = 110;
        orc["weapon"] = "bone club.decayed bones";
        orc["weapon2"] = "";
        orc["drop"] = new JsonArray("tiny potion 4", "lfl1.wolf hide");
        change?.Invoke(orc);
    });

    Asset Built(string game, out BuildOutput output)
    {
        (var assets, _, output) = work.Build();
        return assets["prefabs"].First(asset => asset.Game == game);
    }

    static string[] Texts(Asset asset, string key) => Outfit.Texts(asset.Values[key]);

    [Fact]
    public void FightMatchesTheGame()
    {
        var table = Path.Combine(Path.GetDirectoryName(Workspace.Source)!, "tests", "unit", "fights.inc");
        var rows = File.ReadLines(table).Where(line => line.StartsWith("FIGHT(u8", StringComparison.Ordinal))
            .Select(line => line[(line.LastIndexOf('"') + 3)..^1].Split(", ").Select(cell => float.Parse(cell.TrimEnd('f'), CultureInfo.InvariantCulture)).ToArray()).ToArray();
        Assert.True(rows.Length >= 5);
        Assert.All(rows, row =>
        {
            static float[,] Armor(params float[] parts)
            {
                var armor = new float[Fighter.Parts, Fighter.Types];
                for (var part = 0; part < Fighter.Parts; part++) for (var type = 0; type < 3; type++) armor[part, type] = parts[part];
                return armor;
            }
            var hero = new Fighter { Health = row[0], Period = row[1], Low = row[2], High = row[3], Dodge = row[5], Accuracy = 95, CritChance = 10, Share = [1, 0, 0, 0, 0, 0, 0], Armor = Armor(row[4], row[4], row[4], row[4], row[4], row[4]) };
            var share = new float[Fighter.Types];
            share[(int)row[12]] = 1;
            var enemy = new Fighter
            {
                Health = row[6], Period = row[7], Fear = row[8], Accuracy = row[9], Low = row[10], High = row[11], Share = share, CritChance = row[13], CritPower = row[14],
                Dodge = row[15], Parry = row[16], BlockChance = row[17], Block = row[18], Armor = Armor(row[19], row[20], row[21], row[21], row[22], row[22]),
            };
            var fight = Fight.Run(hero, enemy);
            Assert.Equal(row[23], 100 * fight.Loss, 1.5f);
            Assert.Equal(row[24], 100 * fight.Wins, 2f);
        });
    }

    [Fact]
    public void HeroOfTheFightHitsLikeTheHeroOfTheGame() // голый удар героя идёт без надбавки сложности: 24,3 × 80%
    {
        var (assets, author, _) = work.Build();
        var layers = new EnemyLayers(assets, new ItemCatalog(assets));
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        var enemy = layers.Assemble(orc, Outfit.Of(orc), "equal", 110);
        Assert.Equal(24.3f * .8f, (enemy.Hero.Low + enemy.Hero.High) / 2, .01f);
        Assert.Equal(61.2f, enemy.Hero.Health, .01f);
    }

    [Fact]
    public void EnemyWithoutHealthIsAssembledFromLayers()
    {
        LayeredOrc();
        var orc = Built(Haru, out var output);
        Assert.Equal(47, orc.Values["health"].GetSingle()); // 61,2 × 70% × 110%
        Assert.Equal("bone club.decayed bones", orc.Values["weapon"].GetString());
        Assert.Equal([0f, 0f], orc.Values["damage"].EnumerateArray().Select(value => value.GetSingle())); // урон лежит в дубине
        // Надетое падает с тела, а записанное руками не повторяется.
        Assert.Equal(new[] { "tiny potion 4", "bone club.decayed bones" }.Concat(Fur).Order(), Texts(orc, "drop").Order());
        Assert.DoesNotContain(Haru, LuaTables.Rows(System.Text.Encoding.UTF8.GetString(output.Tables), "EnemyDamage").Keys); // множителя урона нет
    }

    [Fact]
    public void OnlyTheEditedEnemyChanges()
    {
        LayeredOrc();
        Assert.All(work.Changes(), change => Assert.StartsWith(Haru + ":", change));
    }

    [Fact]
    public void HideAndArmorAddUpAndTheSameItemHitsWithStrength()
    {
        var (assets, author, _) = work.Build();
        var layers = new EnemyLayers(assets, new ItemCatalog(assets));
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        var club = new Outfit("bone club.decayed bones", "", Fur);
        var plain = layers.Assemble(orc, club, "equal", 110).Body;
        var form = assets["weapons"].First(asset => asset.Game == "bone club");
        var material = assets["materials"].First(asset => asset.Game == "decayed bones");
        var strength = 1 + (orc.Values["strength"].GetSingle() - 25) * .02f;
        Assert.Equal(form.Values["damage"][0].GetSingle() * material.Values["damage"].GetSingle() * strength, plain.Low, .01f);
        orc.Values["armor"] = System.Text.Json.JsonSerializer.SerializeToElement(3);
        var thick = layers.Assemble(orc, club, "equal", 110).Body;
        Assert.Equal(plain.Armor[1, 0] + 3 * orc.Species!.Values["defenseShare"][0].GetSingle(), thick.Armor[1, 0], .001f);
    }

    [Fact]
    public void EmptyHandsOfAHumanoidAreFists()
    {
        LayeredOrc(orc => orc["weapon"] = "");
        var damage = Built(Haru, out _).Values["damage"];
        Assert.InRange(damage[0].GetSingle(), 4, 6.5f);
        Assert.True(damage[1].GetSingle() > damage[0].GetSingle());
    }

    /// <summary>Копьё гоблина нарисовано в модели: в базу идёт готовый удар, а предмет в добычу.</summary>
    [Fact]
    public void WeaponOfAnUndressableEnemyBecomesItsOwnBlow()
    {
        EditPrefab(Goblins, GoblinF3, goblin =>
        {
            goblin["weapon"] = "stone spear.rock";
            goblin["drop"] = new JsonArray();
        });
        var goblin = Built(GoblinF3, out _);
        Assert.Equal("", goblin.Values["weapon"].GetString());
        Assert.Equal(["stone spear.rock"], Texts(goblin, "drop"));
        Assert.True(goblin.Values["damage"][0].GetSingle() > 0);
    }

    [Theory]
    [InlineData("weapon", "\"bone club.wrong\"", "нет в базе")]
    [InlineData("weapon", "\"bone shield.decayed bones\"", "это щит")]
    [InlineData("role", "\"\"", "ему нужна роль role")]
    [InlineData("role", "\"boss\"", "роли boss нет")]
    [InlineData("tier", "25", "можно до ступени 24")]
    [InlineData("ownDamage", "120", "скрытых множителей урона нет")]
    [InlineData("faction", "\"Хара\"", "фракции Хара нет")]
    public void WrongLayerIsReported(string key, string value, string expected)
    {
        LayeredOrc(orc => orc[key] = JsonNode.Parse(value));
        Assert.Contains(expected, work.Fails());
    }

    [Fact]
    public void ClothesOnABeastAreReported()
    {
        EditPrefab(Goblins, GoblinF3, goblin => goblin["wears"] = new JsonArray("vlfsh.wolf hide"));
        Assert.Contains("нельзя переодеть", work.Fails());
    }

    [Fact]
    public void EnemyFarFromItsRoleIsAWarningNotAnError()
    {
        LayeredOrc(orc => orc["weapon"] = "stone hammer.silicon");
        var problems = new Problems();
        var assets = new AssetSet(work.Assets, problems);
        new Builder(assets, new AuthorFiles(work.Assets), problems).Build();
        Assert.Contains(problems.Warnings, warning => warning.Contains("роль equal обещает 50%", StringComparison.Ordinal));
    }

    [Theory]
    [InlineData("2h stone battle hammer.malachite", false)] // не по силам, как и обещано
    [InlineData("bone club.decayed bones", true)] // слабый враг с этой ролью это ошибка в данных
    public void EnemyBeyondTheHeroIsNotFitted(string weapon, bool warned)
    {
        LayeredOrc(orc => { orc["role"] = "beyond"; orc["weapon"] = weapon; });
        var problems = new Problems();
        var assets = new AssetSet(work.Assets, problems);
        new Builder(assets, new AuthorFiles(work.Assets), problems).Build();
        Assert.Equal(warned, problems.Warnings.Any(warning => warning.Contains("не по силам", StringComparison.Ordinal)));
        Assert.Contains("не по силам", Command("enemy", Haru));
        Assert.Throws<AssetException>(() => Command("suggest", Haru));
    }

    [Theory]
    [InlineData("wears", "[\"mmuniquegipat plate.bronze\"]")]
    [InlineData("weapon", "\"ancient bronze axe.bronze\"")]
    public void ThingTheModelCanNotShowIsAWarning(string key, string value)
    {
        LayeredOrc(orc => orc[key] = JsonNode.Parse(value));
        var problems = new Problems();
        var assets = new AssetSet(work.Assets, problems);
        new Builder(assets, new AuthorFiles(work.Assets), problems).Build();
        Assert.Contains(problems.Warnings, warning => warning.Contains(Haru, StringComparison.Ordinal) && warning.Contains("в игре их не будет видно", StringComparison.Ordinal));
    }

    /// <summary>Доспех и щит мешают врагу уворачиваться так же, как герою: GearBurden в NewCombat.h, лёгкое не мешает.</summary>
    [Fact]
    public void HeavyArmorAndShieldTakeDodge()
    {
        var (assets, author, _) = work.Build();
        var layers = new EnemyLayers(assets, new ItemCatalog(assets));
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        float Dodge(string shield, params string[] wears) => layers.Assemble(orc, new("bone club.decayed bones", shield, wears), "equal", 110).Body.Dodge;
        var bare = Dodge("");
        Assert.Equal(bare, Dodge("", Fur.Where(name => !name.StartsWith('m')).ToArray()), .01f);
        Assert.Equal(bare - .75f, Dodge("", "mfh.wolf hide"), .01f);  // средний шлем: 5 × 15%
        Assert.Equal(bare - 5, Dodge("", "hmp1.steel"), .01f);        // тяжёлый верх: 10 × 50%
        Assert.InRange(bare - Dodge("bone shield.decayed bones"), 0, 7);
    }

    [Theory]
    [InlineData("equal")]
    [InlineData("beyond")]
    public void RoleIsOnlyForLayeredEnemies(string role)
    {
        work.Edit("units/snake.json", file => file["prefabs"]!.AsArray().First(item => (string?)item!["game"] == "SnakeF80")!["role"] = role);
        Assert.Contains("только для врага, собранного из слоёв", work.Fails());
    }

    [Theory]
    [InlineData("TrollGreenF7", "враг 2 акта: шкура зелёного тролля")]
    [InlineData("CyclopsA16", "враг 3 акта")]
    [InlineData("WolfGreyF1", null)]
    public void LateMaterialTellsTheAct(string game, string? expected)
    {
        string text;
        try { text = Command("enemy", game); }
        catch (AssetException problem) { text = problem.Message; } // циклоп выше последнего расчётного героя
        if (expected is null) Assert.DoesNotContain("по материалу", text);
        else Assert.Contains(expected, text);
    }

    [Theory]
    [InlineData("items/materials.json", "[4]")]
    [InlineData("items/weapons.json", "[1, 1]")]
    public void WrongActsAreReported(string file, string value)
    {
        work.Edit(file, items => items["groups"]![0]!["items"]![0]!["acts"] = JsonNode.Parse(value));
        Assert.Contains("нужен список разных актов от 1 до 3", work.Fails());
    }

    string Command(string command, params string[] arguments)
    {
        var assets = new AssetSet(work.Assets, new Problems());
        return new EnemyCommands(assets).Run(command, arguments);
    }

    [Fact]
    public void CardShowsTheEnemyAndWhetherTheRoleFits()
    {
        LayeredOrc();
        var card = Command("enemy", Haru);
        Assert.Contains("здоровье 47", card);
        Assert.Contains("дробящий", card);
        Assert.Contains("опасность", card);
        Assert.DoesNotContain("считается по-старому", card);
        Assert.Contains("считается по-старому", Command("enemy", "DogGreyF3"));
    }

    [Fact]
    public void SuggestionsComeFromTheFactionAndFitTheRole()
    {
        var (assets, author, _) = work.Build();
        var items = new ItemCatalog(assets);
        var layers = new EnemyLayers(assets, items);
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        var result = Assert.Single(new EnemyOutfitter(assets, items, layers).Suggest(orc, "equal", 110, 1, new()));
        Assert.Contains("Хару", result.Source);
        Assert.InRange(result.Found.Count, 1, 3);
        Assert.Equal(result.Found.Count, result.Found.Select(each => each.Enemy.Outfit).Distinct().Count());
        var worn = assets["prefabs"].Where(asset => asset.Values["faction"].GetString() == "Хару").SelectMany(asset => Outfit.Of(asset).Items).Select(name => name.Split('.')[0]).ToHashSet();
        Assert.All(result.Found, each =>
        {
            Assert.InRange(100 * each.Fight.Loss, 40, 60);
            Assert.All(each.Enemy.Outfit.Items, name => Assert.Contains(name.Split('.')[0], worn));
        });
    }

    [Fact]
    public void WithoutAFactionThingsComeFromTheAct()
    {
        EditPrefab(Orcs, Haru, orc => orc["faction"] = "");
        Assert.Throws<AssetException>(() => Command("suggest", Haru, "--role", "equal"));
        var (assets, author, _) = work.Build();
        var items = new ItemCatalog(assets);
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        var result = Assert.Single(new EnemyOutfitter(assets, items, new EnemyLayers(assets, items)).Suggest(orc, "equal", 110, 1, new()));
        Assert.NotEmpty(result.Found);
        Assert.All(result.Found, each =>
        {
            var (form, material) = items.Weapon(each.Enemy.Outfit.Weapon)!.Value;
            var armor = each.Enemy.Outfit.Wears.Select(name => items.Wear(name)!.Value);
            Assert.All(new[] { form, material }.Concat(armor.SelectMany(item => new[] { item.Form.Blueprint, item.Material })),
                item => Assert.Contains(1, item.Values["acts"].EnumerateArray().Select(act => act.GetInt32())));
        });
    }

    [Fact]
    public void OnlyMarkedOrdinaryEquipmentCanBeSuggested()
    {
        var assets = new AssetSet(work.Assets, new Problems());
        var items = new ItemCatalog(assets);
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        var picker = new EnemyOutfitter(assets, items, new EnemyLayers(assets, items));
        var pins = new Pins("bone club.decayed bones", Pins.Nothing);
        var weapon = items.Weapon(pins.Weapon!)!.Value;
        int Tried(int? act) => picker.Suggest(orc, "equal", 110, act, pins).Sum(result => result.Tried);
        Assert.True(Tried(null) > 0);
        weapon.Form.Values["special"] = System.Text.Json.JsonSerializer.SerializeToElement(true);
        Assert.Equal(0, Tried(null));
        Assert.Equal(0, Tried(1));
        weapon.Form.Values["special"] = System.Text.Json.JsonSerializer.SerializeToElement(false);
        weapon.Material.Values["acts"] = System.Text.Json.JsonSerializer.SerializeToElement(Array.Empty<int>());
        Assert.Equal(0, Tried(null));
        Assert.Equal(0, Tried(1));
    }

    [Fact]
    public void PinnedWeaponStays()
    {
        var text = Command("suggest", Haru, "--role", "equal", "--kind", "110", "--weapon", "bone club.decayed bones", "--second", "-");
        Assert.Contains("\"weapon\": \"bone club.decayed bones\", \"weapon2\": \"\"", text);
        Assert.DoesNotContain("stone hammer", text);
    }

    /// <summary>Правила пары: PairPoints и ParryBoth в NewCombat.h.</summary>
    [Fact]
    public void HandsOfAPairStrikeInTurnAndFaster()
    {
        var (assets, author, _) = work.Build();
        var layers = new EnemyLayers(assets, new ItemCatalog(assets));
        var orc = assets["prefabs"].First(asset => asset.Game == Haru);
        Fighter With(string right, string left) => layers.Assemble(orc, new(right, left, Fur), "equal", 110).Body;
        const string Sword = "bone sword.decayed bones", Axe = "bone axe.decayed bones";
        Fighter sword = With(Sword, ""), axe = With(Axe, ""), pair = With(Sword, Axe);
        Assert.Equal((sword.Low, sword.High), (pair.Low, pair.High));
        Assert.Equal((axe.Low, axe.High), (pair.Left!.Low, pair.Left.High));
        Assert.Equal(axe.Share, pair.Left.Share);
        Assert.Equal((sword.Period + axe.Period) / 2 / 1.3f, pair.Period, 1.5f); // сервер отбрасывает доли тика
        Assert.Equal(100 - (100 - sword.Parry) * (100 - axe.Parry) / 100, pair.Parry, .01f);

        var hero = layers.Assemble(orc, new(Sword, "", Fur), "equal", 110).Hero;
        Assert.Equal(Fight.Run(hero, pair with { Left = null }), Fight.Run(hero, pair with { Left = pair with { Left = null } })); // одинаковые руки
        Assert.True(Fight.Run(hero, pair with { Left = pair.Left with { Low = 0, High = 0 } }).Loss < Fight.Run(hero, pair with { Left = null }).Loss * .7f);
    }

    [Fact]
    public void PairsAreSuggestedToThoseWhoseFactionWearsThem()
    {
        var text = Command("suggest", "GZOrcMaleF5", "--role", "equal", "--kind", "110", "--second", "pair");
        Assert.Matches("\"weapon\": \"(.+?)\", \"weapon2\": \"\\1\"", text);
        Assert.Contains("руки бьют по очереди", text);

        var (assets, author, _) = work.Build();
        var items = new ItemCatalog(assets);
        var layers = new EnemyLayers(assets, items);
        var orc = assets["prefabs"].First(asset => asset.Game == "GZOrcMaleF5");
        var tried = new EnemyOutfitter(assets, items, layers).Suggest(orc, "equal", 110, null, new("bone sword.decayed bones"));
        var alone = new EnemyOutfitter(assets, items, layers).Suggest(orc, "equal", 110, null, new("bone sword.decayed bones", Pins.Nothing));
        Assert.True(tried[0].Tried > alone[0].Tried); // без закрепления пара сама попадает в перебор
        orc.Values["perkMelee"] = System.Text.Json.JsonSerializer.SerializeToElement(24); // мечу нужно 10, паре 25
        var weak = new EnemyOutfitter(assets, items, layers).Suggest(orc, "equal", 110, null, new("bone sword.decayed bones"));
        Assert.True(weak[0].Tried < tried[0].Tried);
    }

    [Theory]
    [InlineData("bone sword.decayed bones", "2h bone club.decayed bones", "держат двумя руками, в пару не годится")]
    [InlineData("", "bone sword.decayed bones", "в правой руке пусто")]
    public void WrongPairIsExplained(string right, string left, string expected)
    {
        LayeredOrc(orc => (orc["weapon"], orc["weapon2"]) = (right, left));
        Assert.Contains(expected, Assert.Throws<AssetException>(() => work.Build()).Message);
    }

    [Fact]
    public void SuggestingWritesNothing()
    {
        string Everything() => string.Concat(Directory.EnumerateFiles(work.Assets, "*.json", SearchOption.AllDirectories).Order(StringComparer.Ordinal).Select(File.ReadAllText));
        var before = Everything();
        Command("suggest", Haru, "--role", "equal", "--act", "1");
        Assert.Equal(before, Everything());
    }

    [Theory]
    [InlineData("enemy", "нет в Assets/units", "Nobody")]
    [InlineData("enemy", "это не один враг", "Орк (клан Хару)")]
    [InlineData("suggest", "нельзя переодеть", "WolfGreyF1")]
    [InlineData("suggest", "роль не задана", "Human Kania Gang DG F10")]
    [InlineData("suggest", "от 1 до 3", Haru, "--role", "equal", "--act", "9")]
    [InlineData("enemy", "Ключа --act", Haru, "--act", "1")]
    public void WrongCommandIsExplained(string command, string expected, params string[] arguments) =>
        Assert.Contains(expected, Assert.Throws<AssetException>(() => Command(command, arguments)).Message);
}
