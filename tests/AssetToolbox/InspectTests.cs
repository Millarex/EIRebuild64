namespace EIRebuild64.AssetToolbox.Tests;

/// <summary>Просмотр карт и архивов: команды map и archive. Карта и тексты собраны здесь же, файлы мода не нужны.</summary>
public sealed class InspectTests : IDisposable
{
    readonly string root = Directory.CreateTempSubdirectory("ei-inspect-").FullName;
    string Map => Path.Combine(root, "Maps", "zone1.mob");
    string Texts => Path.Combine(root, "res", "texts.res");

    public InspectTests()
    {
        Directory.CreateDirectory(Path.Combine(root, "Maps"));
        Directory.CreateDirectory(Path.Combine(root, "res"));
        byte[] unit = [.. Chunk(0xBBBB0002, Tlv.String("GoblinF2")), .. Chunk(0xBBBB0008, [1, 0, 0, 0, .. Chunk(0xBBBB0008, Tlv.Text.GetBytes("stone axe.silicon"))]), .. Common(1766, 295.6f, 164.4f, "GoblV2", 7)];
        File.WriteAllBytes(Map, Chunk(0xA000, [
            .. Chunk(0xACCEECCB, Coded("GoblV2 : object,\nПривет", 12345)),
            .. Chunk(0xB000, [.. Chunk(0xBBBB0000, unit), .. Chunk(0xBBAC0000, Common(14, 134, 185, "RogueChest", 0)), .. Chunk(0xB001, Common(1352, 222, 8, "Stub00", 0))]),
        ]));
        File.WriteAllBytes(Texts, Archive(("map.txt", "## #zone zone_name\r\n#zone gz1g gipat game\r\n#res\r\nzone1 zone1\r\n"), ("zone gz1g", "Развалины\r\nОписание"), ("unit goblinf2", "Гоблин\r\n"), ("weapon stone axe silicon", "Кремнёвый топор\r\n")));
    }

    public void Dispose() => Directory.Delete(root, true);

    static byte[] Chunk(uint id, byte[] data) => [.. BitConverter.GetBytes(id), .. BitConverter.GetBytes(data.Length + 8), .. data];

    static byte[] Common(uint id, float x, float y, string name, byte side) =>
        [.. Chunk(0xB002, BitConverter.GetBytes(id)), .. Chunk(0xB004, Tlv.Text.GetBytes(name)), .. Chunk(0xB009, [.. BitConverter.GetBytes(x), .. BitConverter.GetBytes(y), 0, 0, 0, 0]), .. Chunk(0xB011, [side])];

    static byte[] Coded(string text, uint seed)
    {
        var data = Tlv.Text.GetBytes(text);
        var state = seed;
        for (var at = 0; at < data.Length; at++) data[at] ^= (byte)((state = unchecked(state * 214013 + 2531011)) >> 16);
        return [.. BitConverter.GetBytes(seed), .. data];
    }

    static byte[] Archive(params (string Name, string Text)[] files)
    {
        var (data, table, names) = (new List<byte>(), new List<byte>(), new List<byte>());
        foreach (var (name, text) in files)
        {
            var content = Tlv.Text.GetBytes(text);
            table.AddRange([.. BitConverter.GetBytes(-1), .. BitConverter.GetBytes(content.Length), .. BitConverter.GetBytes(16 + data.Count), 0, 0, 0, 0, .. BitConverter.GetBytes((ushort)name.Length), .. BitConverter.GetBytes(names.Count)]);
            data.AddRange(content);
            names.AddRange(Tlv.Text.GetBytes(name));
        }
        return [.. BitConverter.GetBytes(0x019CE23C), .. BitConverter.GetBytes(files.Length), .. BitConverter.GetBytes(16 + data.Count), .. BitConverter.GetBytes(names.Count), .. data, .. table, .. names];
    }

    [Fact]
    public void MapShowsRussianNamesPlacesAndItems()
    {
        var text = InspectCommands.Run("map", [Map]);
        Assert.StartsWith("Развалины, файл zone1", text);
        Assert.Contains("1766  296:164  Гоблин · GoblinF2, сторона 7", text);
        Assert.Contains("Кремнёвый топор (stone axe.silicon)", text);
        Assert.Contains("RogueChest", text);
        Assert.DoesNotContain("Stub00", text);
        Assert.Contains("Показано 2 из 3.", text);
    }

    [Theory]
    [InlineData("Показано 1 из 3.", "--near", "134:180")]
    [InlineData("Показано 0 из 3.", "--near", "134:180:4")]
    [InlineData("Показано 1 из 3.", "--find", "кремнёвый")]
    [InlineData("Показано 1 из 3.", "--all", "--find", "1352")]
    public void MapFilters(string expected, params string[] keys) => Assert.Contains(expected, InspectCommands.Run("map", [Map, .. keys]));

    [Fact]
    public void ScriptIsDecoded()
    {
        Assert.Equal("GoblV2 : object,\nПривет", InspectCommands.Run("map", [Map, "--script"]));
        Assert.Equal("  2: Привет", InspectCommands.Run("map", [Map, "--script", "--find", "привет"]).TrimEnd());
    }

    [Fact]
    public void MapWorksWithoutTexts()
    {
        File.Delete(Texts);
        Assert.Contains("моб без названия · GoblinF2", InspectCommands.Run("map", [Map]));
    }

    [Fact]
    public void ArchiveListsSearchesAndExtracts()
    {
        Assert.Contains("unit goblinf2", InspectCommands.Run("archive", [Texts]));
        var found = InspectCommands.Run("archive", [Texts, "--find", "ТОПОР"]);
        Assert.StartsWith("weapon stone axe silicon", found);
        Assert.DoesNotContain("zone", found);
        var target = Path.Combine(root, "zone.txt");
        InspectCommands.Run("archive", [Texts, "--extract", "ZONE GZ1G", target]);
        Assert.Equal("Развалины\r\nОписание", Tlv.Text.GetString(File.ReadAllBytes(target)));
        Assert.Contains("не перезаписываю", Assert.Throws<AssetException>(() => InspectCommands.Run("archive", [Texts, "--extract", "zone gz1g", target])).Message);
    }

    [Fact]
    public void DamagedFilesAreReportedNotRead()
    {
        File.WriteAllBytes(Map, File.ReadAllBytes(Map)[..^5]);
        File.WriteAllBytes(Texts, File.ReadAllBytes(Texts)[..^5]);
        Assert.Contains("повреждена карта", Assert.Throws<AssetException>(() => InspectCommands.Run("map", [Map])).Message);
        Assert.Contains("выходит за конец файла", Assert.Throws<AssetException>(() => InspectCommands.Run("archive", [Texts])).Message);
        Assert.Contains("не архив RES", Assert.Throws<AssetException>(() => InspectCommands.Run("archive", [Map])).Message);
    }
}
