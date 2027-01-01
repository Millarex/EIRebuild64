using System.Text.Json.Nodes;

namespace EIRebuild64.AssetToolbox.Tests;

/// <summary>Временная копия Assets, которую тест может портить.</summary>
public sealed class Workspace : IDisposable
{
    public static readonly string Source = FindAssets();
    readonly string root = Directory.CreateTempSubdirectory("ei-assets-").FullName;

    public string Assets => Path.Combine(root, "Assets");
    public string Mod => Path.Combine(root, "mod");

    public Workspace()
    {
        foreach (var file in Directory.EnumerateFiles(Source, "*", SearchOption.AllDirectories))
        {
            var target = Path.Combine(Assets, Path.GetRelativePath(Source, file));
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            File.Copy(file, target);
        }
    }

    public void Edit(string file, Action<JsonNode> change)
    {
        var path = Path.Combine(Assets, file);
        var node = JsonNode.Parse(File.ReadAllText(path))!;
        change(node);
        File.WriteAllText(path, node.ToJsonString());
    }

    public (AssetSet Assets, AuthorFiles Author, BuildOutput Output) Build()
    {
        var problems = new Problems();
        var assets = new AssetSet(Assets, problems);
        var author = new AuthorFiles(Assets);
        return (assets, author, new Builder(assets, author, problems).Build());
    }

    public string Fails() => Assert.Throws<AssetException>(() => Build()).Message;

    static readonly Lazy<HashSet<string>> Repository = new(() => { using var untouched = new Workspace(); return [.. untouched.AllChanges()]; });

    /// <summary>Что изменил сам тест, без отличий репозитория от мода.</summary>
    public List<string> Changes() => [.. AllChanges().Where(change => !Repository.Value.Contains(change))];

    /// <summary>Все отличия от мода.</summary>
    public List<string> AllChanges()
    {
        var (assets, author, output) = Build();
        return Comparison.Run(assets, author, output);
    }

    /// <summary>Папка мода с базами автора в архиве RES и tables.lua.</summary>
    public ModFolder CreateMod(byte[]? units = null)
    {
        var author = new AuthorFiles(Assets);
        Directory.CreateDirectory(Path.Combine(Mod, "res"));
        Directory.CreateDirectory(Path.Combine(Mod, "lua"));
        File.WriteAllBytes(Path.Combine(Mod, "lua", "tables.lua"), author.Tables);
        using var archive = new BinaryWriter(File.Create(Path.Combine(Mod, "res", "database.res")));
        var files = new[] { ("items.idb", author.Items), ("spells.sdb", author.Spells), ("units.udb", units ?? author.Units) };
        archive.Write(0x019CE23C);
        archive.Write(files.Length);
        archive.Write(16 + files.Sum(file => file.Item2.Length));
        archive.Write(files.Sum(file => file.Item1.Length));
        foreach (var (_, data) in files) archive.Write(data);
        var (offset, name) = (16, 0);
        foreach (var (title, data) in files)
        {
            archive.Write(-1); archive.Write(data.Length); archive.Write(offset); archive.Write(0);
            archive.Write((ushort)title.Length); archive.Write(name);
            offset += data.Length; name += title.Length;
        }
        foreach (var (title, _) in files) archive.Write(Tlv.Text.GetBytes(title));
        return new ModFolder(Mod);
    }

    public void Dispose() => Directory.Delete(root, true);

    static string FindAssets()
    {
        for (var folder = new DirectoryInfo(AppContext.BaseDirectory); folder is not null; folder = folder.Parent)
            if (File.Exists(Path.Combine(folder.FullName, "Assets", "properties.json"))) return Path.Combine(folder.FullName, "Assets");
        throw new DirectoryNotFoundException("Не найдена папка Assets");
    }
}
