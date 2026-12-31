using System.Globalization;
using System.Text;

namespace EIRebuild64.AssetToolbox;

/// <summary>Команды map и archive: посмотреть, что лежит в картах и архивах мода. Файлы мода не меняют, папка Assets им не нужна.</summary>
public static class InspectCommands
{
    public const string Usage = """
          map карта.mob      мобы, рычаги, сундуки и ловушки карты с координатами
              --find текст       только те, где есть этот текст: имя, номер, вещь, задание
              --near x:y         только рядом с точкой, 20 метров. Другое расстояние: x:y:метры
              --all              вместе с кострами, деревьями и домами
              --script           вместо объектов показать скрипт карты, с --find только подходящие строки
          archive файл.res   что лежит в архиве. Карты высот .mpr устроены так же
              --find текст       в каких файлах архива встречается текст, со строками
              --extract имя куда достать один файл
        """;

    static readonly string[] ItemTexts = ["weapon", "armor", "litem", "qitem", "questitem", "spell"];

    public static bool Knows(string command) => command is "map" or "archive";

    public static string Run(string command, IReadOnlyList<string> arguments)
    {
        if (arguments.Count == 0) throw new AssetException($"После {command} нужен путь к файлу");
        string? find = null, near = null;
        string[]? extract = null;
        var (all, script) = (false, false);
        for (var at = 1; at < arguments.Count; at++)
        {
            string Next(string what) => ++at < arguments.Count ? arguments[at] : throw new AssetException($"После {what}");
            switch (command, arguments[at])
            {
                case (_, "--find"): find = Next("--find нужен текст"); break;
                case ("map", "--near"): near = Next("--near нужна точка x:y"); break;
                case ("map", "--all"): all = true; break;
                case ("map", "--script"): script = true; break;
                case ("archive", "--extract"): extract = [Next("--extract нужно имя файла в архиве"), Next("имени нужен путь, куда положить файл")]; break;
                default: throw new AssetException($"Команда {command} не знает {arguments[at]}");
            }
        }
        var path = arguments[0];
        if (!File.Exists(path)) throw new AssetException($"Файл не найден: {path}");
        var data = File.ReadAllBytes(path);
        var title = Path.GetFileName(path);
        if (command == "archive") return Archive(new ResArchive(data, title), find, extract);
        var map = new MapFile(data, title);
        return script ? Lines(map.Script, find) : Map(map, Texts(path), Path.GetFileNameWithoutExtension(path), find, near, all);
    }

    static string Archive(ResArchive archive, string? find, string[]? extract)
    {
        if (extract is [var name, var target])
        {
            var data = archive.Find(name) ?? throw new AssetException($"В архиве нет {name}");
            if (File.Exists(target)) throw new AssetException($"Файл уже есть, не перезаписываю: {target}");
            File.WriteAllBytes(target, data);
            return $"{name}: {data.Length} байт в {target}{Environment.NewLine}";
        }
        var output = new StringBuilder();
        foreach (var file in archive.Files.OrderBy(file => file.Name, StringComparer.OrdinalIgnoreCase))
        {
            if (find is null) output.AppendLine(CultureInfo.InvariantCulture, $"{file.Size,10}  {file.Name}");
            else
            {
                var lines = Lines(Lossy.GetString(archive.Find(file.Name)!), find);
                if (lines.Length > 0 || Has(file.Name, find)) output.AppendLine(file.Name).Append(lines);
            }
        }
        return output.Length > 0 ? output.ToString() : "Ничего не найдено." + Environment.NewLine;
    }

    // В архиве лежат и двоичные файлы, поэтому непонятные байты не ошибка.
    static readonly Encoding Lossy = Encoding.GetEncoding(Tlv.Text.CodePage, EncoderFallback.ReplacementFallback, DecoderFallback.ReplacementFallback);

    static bool Has(string text, string find) => text.Contains(find, StringComparison.OrdinalIgnoreCase);

    static string Lines(string text, string? find)
    {
        if (find is null) return text;
        var output = new StringBuilder();
        var number = 0;
        foreach (var line in text.Split('\n'))
        {
            number++;
            var at = line.IndexOf(find, StringComparison.OrdinalIgnoreCase);
            if (at < 0) continue;
            var start = Math.Max(0, at - 80);
            var part = line.Substring(start, Math.Min(line.Length - start, 200));
            output.AppendLine(CultureInfo.InvariantCulture, $"  {number}: {new string([.. part.Select(letter => char.IsControl(letter) ? ' ' : letter)]).Trim()}");
        }
        return output.ToString();
    }

    static string Map(MapFile map, ResArchive? texts, string file, string? find, string? near, bool all)
    {
        var point = near is null ? null : Point(near);
        var output = new StringBuilder(Location(texts, file) is { } location ? $"{location}, файл {file}{Environment.NewLine}" : "");
        var shown = 0;
        foreach (var item in map.Items.OrderBy(item => item.Kind).ThenBy(item => item.X).ThenBy(item => item.Y))
        {
            if (!all && item.Kind is (MapObjectKind.Fire or MapObjectKind.Decoration)) continue;
            if (point is [var x, var y, var radius] && Math.Sqrt(Math.Pow(item.X - x, 2) + Math.Pow(item.Y - y, 2)) > radius) continue;
            var line = Line(item, texts);
            if (find is not null && !Has(line, find)) continue;
            output.AppendLine(line);
            shown++;
        }
        return output.AppendLine(CultureInfo.InvariantCulture, $"Показано {shown} из {map.Items.Count}.").ToString();
    }

    static string Line(MapObject item, ResArchive? texts)
    {
        var name = item.Kind switch
        {
            MapObjectKind.Unit => $"{Title(texts, "unit " + item.Prototype) ?? "моб без названия"} · {item.Prototype}, сторона {item.Side}",
            MapObjectKind.Lever => "рычаг, дверь или сундук",
            MapObjectKind.Trap => "ловушка",
            MapObjectKind.Fire => "огонь",
            _ => "предмет обстановки",
        };
        var line = string.Create(CultureInfo.InvariantCulture, $"{item.Id,6}  {item.X:0}:{item.Y:0}  {name}, имя {item.Name}, модель {item.Model}");
        if (item.Quest.Length > 0) line += $", задание {item.Quest}";
        return item.Items.Count == 0 ? line : $"{line} · {string.Join(", ", item.Items.Select(thing => ItemTitle(texts, thing) is { } title ? $"{title} ({thing})" : thing))}";
    }

    static float[] Point(string text)
    {
        var parts = text.Split(':');
        var numbers = parts.Select(part => float.TryParse(part, NumberStyles.Float, CultureInfo.InvariantCulture, out var number) ? number : float.NaN).ToArray();
        if (numbers.Length is not (2 or 3) || numbers.Any(float.IsNaN)) throw new AssetException($"Точка \"{text}\" не читается. Нужно x:y или x:y:метры, например 222:8:15");
        return numbers.Length == 3 ? numbers : [.. numbers, 20];
    }

    /// <summary>Тексты мода лежат рядом с картами: Maps/карта.mob и res/texts.res. Без них команда работает, но без русских названий.</summary>
    static ResArchive? Texts(string map)
    {
        var path = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(map))!, "..", "res", "texts.res");
        return File.Exists(path) ? new ResArchive(File.ReadAllBytes(path), "texts.res") : null;
    }

    static string? Title(ResArchive? texts, string name) =>
        texts?.Find(name) is { } data && Lossy.GetString(data).Split('\n', '\0')[0].Trim() is { Length: > 0 } title ? title : null;

    static string? ItemTitle(ResArchive? texts, string item) =>
        ItemTexts.Select(kind => Title(texts, $"{kind} {item.Replace('.', ' ')}")).FirstOrDefault(title => title is not null);

    /// <summary>Название локации по файлу карты. В map.txt после #zone имя и #res идёт строка «рельеф карта».</summary>
    static string? Location(ResArchive? texts, string file)
    {
        if (texts?.Find("map.txt") is not { } data) return null;
        var (zone, after) = ("", false);
        foreach (var line in Lossy.GetString(data).Split('\n').Select(line => line.Trim()))
        {
            var words = line.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
            if (words is ["#zone", var name, ..]) zone = name;
            else if (after && words.Length > 1 && words[1].Equals(file, StringComparison.OrdinalIgnoreCase)) return Title(texts, "zone " + zone);
            after = line == "#res";
        }
        return null;
    }
}
