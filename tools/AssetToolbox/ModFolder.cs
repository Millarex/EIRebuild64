using System.Security.Cryptography;
using System.Text.Json;

namespace EIRebuild64.AssetToolbox;

/// <summary>
/// Ставит собранные файлы в корень папки мода и убирает их. Игра ищет данные сначала там, потом в res/database.res и lua/,
/// поэтому файлы мода не меняются: убрать наши достаточно, чтобы вернулась прежняя база.
/// </summary>
public sealed class ModFolder(string folder)
{
    public const string MarkerName = "EIRebuild64-data.json";
    string Marker => Path.Combine(folder, MarkerName);

    public void Install(BuildOutput output, AuthorFiles author)
    {
        CheckAuthor(author);
        var marks = ReadMarks();
        foreach (var (name, data) in output.Files)
        {
            var target = Path.Combine(folder, name);
            if (File.Exists(target) && Hash(File.ReadAllBytes(target)) is var hash && hash != Hash(data) && !marks.GetValueOrDefault(name, []).Contains(hash))
                throw new AssetException($"В папке мода лежит чужой {name}: {target}. Мы его не ставили или его правили после установки. Уберите его и повторите");
        }
        // Метка пишется первой и помнит прежние файлы: прерванная установка останется узнаваемой.
        WriteMarks(output.Files.ToDictionary(file => file.Name, file => marks.GetValueOrDefault(file.Name, []).Append(Hash(file.Data)).Distinct().ToArray()));
        foreach (var (name, data) in output.Files)
        {
            var target = Path.Combine(folder, name);
            if (File.Exists(target) && Hash(File.ReadAllBytes(target)) == Hash(data)) continue;
            File.WriteAllBytes(target + ".new", data);
            File.Move(target + ".new", target, true);
        }
        WriteMarks(output.Files.ToDictionary(file => file.Name, file => new[] { Hash(file.Data) }));
    }

    /// <summary>Убирает наши файлы. Возвращает false, если их не было.</summary>
    public bool Remove()
    {
        var marks = ReadMarks();
        var ours = BuildOutput.Names.Select(name => Path.Combine(folder, name)).Where(File.Exists).ToArray();
        var foreign = ours.Where(path => !marks.GetValueOrDefault(Path.GetFileName(path), []).Contains(Hash(File.ReadAllBytes(path)))).ToArray();
        if (foreign.Length > 0)
            throw new AssetException($"Эти файлы поставили не мы, или их правили после установки, поэтому они не удалены: {string.Join(", ", foreign)}. Чтобы вернуть базу мода, уберите их сами");
        foreach (var path in ours) File.Delete(path);
        File.Delete(Marker);
        return ours.Length > 0;
    }

    void CheckAuthor(AuthorFiles author)
    {
        var archive = Path.Combine(folder, "res", "database.res");
        if (File.Exists(Path.ChangeExtension(archive, ".pak"))) throw new AssetException($"В папке мода есть res/database.pak, сверить с ним наши данные сборщик пока не умеет: {folder}");
        var tables = Path.Combine(folder, "lua", "tables.lua");
        foreach (var path in new[] { archive, tables })
            if (!File.Exists(path)) throw new AssetException($"В папке мода нет файла {path}");
        var data = new ResArchive(File.ReadAllBytes(archive), "res/database.res");
        byte[] Database(string name) => data.Find(name) ?? throw new AssetException($"В архиве мода res/database.res нет {name}");
        var different = new List<string>();
        if (!Database("units.udb").AsSpan().SequenceEqual(author.Units)) different.Add("units.udb в res/database.res");
        if (!Database("items.idb").AsSpan().SequenceEqual(author.Items)) different.Add("items.idb в res/database.res");
        if (!Database("spells.sdb").AsSpan().SequenceEqual(author.Spells)) different.Add("spells.sdb в res/database.res");
        if (!File.ReadAllBytes(tables).AsSpan().SequenceEqual(author.Tables)) different.Add("lua/tables.lua");
        if (different.Count > 0)
            throw new AssetException($"Мод не той версии, от которой собраны наши данные ({AuthorFiles.Version}). Отличаются: {string.Join(", ", different)}. Данные не установлены, чтобы не затереть чужие правки");
    }

    static string Hash(byte[] data) => Convert.ToHexString(SHA256.HashData(data));

    Dictionary<string, string[]> ReadMarks()
    {
        if (!File.Exists(Marker)) return [];
        try { return JsonSerializer.Deserialize<Dictionary<string, string[]>>(File.ReadAllText(Marker)) ?? []; }
        catch (JsonException) { throw new AssetException($"Не читается наша метка в папке мода: {Marker}. Удалите её и файлы {string.Join(", ", BuildOutput.Names)} рядом, если они есть"); }
    }

    void WriteMarks(Dictionary<string, string[]> marks)
    {
        File.WriteAllText(Marker + ".new", JsonSerializer.Serialize(marks, Schema.Readable));
        File.Move(Marker + ".new", Marker, true);
    }
}
