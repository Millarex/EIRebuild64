using System.Text.Json;
using System.Text.RegularExpressions;

namespace EIRebuild64.Assets;

public sealed class WikiFiles
{
    readonly string source;
    readonly HashSet<string> files = ["index.json", "combat-log.png"];

    public WikiFiles(string assets)
    {
        source = Path.Combine(assets, "wiki");
        try
        {
            using var index = JsonDocument.Parse(File.ReadAllBytes(Path.Combine(source, "index.json")));
            var root = index.RootElement;
            Collect(root.GetProperty("items"), 0);
            if (!files.Any(name => name.EndsWith(".md", StringComparison.Ordinal) && name == root.GetProperty("start").GetString()))
                throw new AssetException("wiki/index.json: начальной статьи нет в оглавлении");
        }
        catch (Exception error) when (error is JsonException or KeyNotFoundException or InvalidOperationException)
        {
            throw new AssetException($"wiki/index.json: {error.Message}");
        }
        foreach (var name in files)
        {
            var file = new FileInfo(Path.Combine(source, name));
            if (!file.Exists || file.Length == 0)
                throw new AssetException($"Отсутствует или пуст файл wiki/{name}");
            if (file.Extension != ".md") continue;
            foreach (Match link in Regex.Matches(File.ReadAllText(file.FullName), @"(!?)\[[^\]\r\n]*\]\(([^)\r\n]+)\)"))
            {
                var target = link.Groups[2].Value;
                var image = link.Groups[1].Length > 0;
                if (!files.Contains(target) || (image ? target != "combat-log.png" : !target.EndsWith(".md", StringComparison.Ordinal)))
                    throw new AssetException($"wiki/{name}: неизвестная ссылка {target}");
            }
        }
    }

    void Collect(JsonElement items, int depth)
    {
        if (depth > 12 || items.GetArrayLength() == 0)
            throw new AssetException("wiki/index.json: пустой раздел или более 12 уровней вложенности");
        foreach (var item in items.EnumerateArray())
        {
            var section = item.TryGetProperty("children", out var children);
            if (string.IsNullOrWhiteSpace(item.GetProperty("title").GetString()) ||
                section == item.TryGetProperty("file", out var file))
                throw new AssetException("wiki/index.json: нужны title и ровно одно из полей file или children");
            if (section)
            {
                Collect(children, depth + 1);
                continue;
            }
            var name = file.GetString() ?? "";
            if (!Regex.IsMatch(name, @"\A[a-z0-9._-]+\.md\z") || !files.Add(name))
                throw new AssetException($"wiki/index.json: недопустимое или повторное имя {name}");
        }
    }

    public void CopyTo(string folder)
    {
        var target = Directory.CreateDirectory(Path.Combine(folder, "wiki"));
        if (target.Attributes.HasFlag(FileAttributes.ReparsePoint))
            throw new AssetException("Папка wiki не должна быть ссылкой");
        foreach (var name in files)
        {
            var file = new FileInfo(Path.Combine(target.FullName, name));
            if (file.LinkTarget != null)
                throw new AssetException($"Файл wiki/{name} не должен быть ссылкой");
            File.Copy(Path.Combine(source, name), file.FullName, true);
        }
    }
}
