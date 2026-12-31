using System.Text.Json;
using System.Text;
using System.Buffers.Binary;
using System.Text.RegularExpressions;

namespace EIRebuild64.AssetToolbox;

public sealed class WikiFiles
{
    readonly string source;
    readonly HashSet<string> files = ["index.json"];

    public WikiFiles(string assets)
    {
        source = Path.Combine(assets, "wiki");
        try
        {
            using var index = JsonDocument.Parse(File.ReadAllBytes(CheckedFile(source, "index.json", false)));
            var root = index.RootElement;
            Collect(root.GetProperty("items"), 0);
            var start = root.GetProperty("start").GetString();
            if (start == null || !start.EndsWith(".md", StringComparison.Ordinal) || !files.Contains(start))
                throw new AssetException("wiki/index.json: начальной статьи нет в оглавлении");
        }
        catch (Exception error) when (error is JsonException or KeyNotFoundException or InvalidOperationException)
        {
            throw new AssetException($"wiki/index.json: {error.Message}");
        }
        const string background = "background.png";
        if (File.Exists(Path.Combine(source, background)))
        {
            ValidateImage(background);
            files.Add(background);
        }
        foreach (var name in files.Where(file => file.EndsWith(".md", StringComparison.Ordinal)).ToArray())
        {
            var file = new FileInfo(CheckedFile(source, name, false));
            if (!file.Exists || file.Length is 0 or > 1048576)
                throw new AssetException($"Файл wiki/{name} отсутствует, пуст или больше 1 МиБ");
            string text;
            try { text = new UTF8Encoding(false, true).GetString(File.ReadAllBytes(file.FullName)); }
            catch (DecoderFallbackException) { throw new AssetException($"wiki/{name}: нужен UTF-8"); }
            foreach (Match link in Regex.Matches(text, @"(!?)\[[^\]\r\n]*\]\(([^)\r\n]*)\)"))
            {
                var image = link.Groups[1].Length > 0;
                var target = Resolve(name, link.Groups[2].Value, image ? ".png" : ".md");
                if (!image && !files.Contains(target))
                    throw new AssetException($"wiki/{name}: неизвестная ссылка {target}");
                if (image && files.Add(target)) ValidateImage(target);
            }
        }
    }

    static string Resolve(string article, string reference, string extension)
    {
        var parts = article.Split('/').SkipLast(1).ToList();
        foreach (var part in reference.Split('/'))
        {
            if (part == ".") continue;
            if (part == ".." && parts.Count > 0)
            {
                parts.RemoveAt(parts.Count - 1);
                continue;
            }
            if (!Regex.IsMatch(part, @"\A[a-z0-9._-]+\z") || part.EndsWith('.'))
                throw new AssetException($"wiki/{article}: недопустимый путь {reference}");
            parts.Add(part);
        }
        var result = string.Join('/', parts);
        if (Path.GetExtension(result) != extension || Path.GetFileName(result) == extension)
            throw new AssetException($"wiki/{article}: ожидался путь к {extension}, получен {reference}");
        return result;
    }

    void ValidateImage(string name)
    {
        var path = CheckedFile(source, name, false);
        Span<byte> header = stackalloc byte[24];
        using var stream = File.OpenRead(path);
        if (stream.Length < header.Length) throw new AssetException($"Повреждён wiki/{name}");
        stream.ReadExactly(header);
        if (!header[..8].SequenceEqual(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 }) ||
            !header[12..16].SequenceEqual("IHDR"u8) ||
            BinaryPrimitives.ReadUInt32BigEndian(header[16..]) is 0 or > 4096 ||
            BinaryPrimitives.ReadUInt32BigEndian(header[20..]) is 0 or > 4096)
            throw new AssetException($"wiki/{name}: нужен PNG до 4096 × 4096");
    }

    static string CheckedFile(string root, string name, bool create)
    {
        var directory = new DirectoryInfo(root);
        foreach (var part in name.Split('/').Prepend("").SkipLast(1))
        {
            if (part.Length > 0) directory = new DirectoryInfo(Path.Combine(directory.FullName, part));
            if (directory.LinkTarget != null) throw new AssetException($"wiki/{name}: ссылка на каталог");
            if (create) directory.Create();
        }
        var file = new FileInfo(Path.Combine(directory.FullName, Path.GetFileName(name)));
        if (file.LinkTarget != null) throw new AssetException($"wiki/{name}: ссылка на файл");
        if (!create && !file.Exists) throw new AssetException($"Отсутствует файл wiki/{name}");
        return file.FullName;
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
            if (Resolve("", name, ".md") != name || !files.Add(name))
                throw new AssetException($"wiki/index.json: недопустимое или повторное имя {name}");
        }
    }

    public void CopyTo(string folder)
    {
        var target = Path.Combine(folder, "wiki");
        foreach (var name in files)
            File.Copy(CheckedFile(source, name, false), CheckedFile(target, name, true), true);
    }
}
