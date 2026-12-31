using System.Globalization;
using System.Text;

namespace EIRebuild64.AssetToolbox;

/// <summary>Находит и заменяет таблицы вида "Имя = { ... }" в тексте tables.lua. Остальной текст не трогает.</summary>
public static class LuaTables
{
    /// <summary>Границы таблицы вместе со скобками.</summary>
    public static Range Find(string text, string table)
    {
        for (var line = 0; line >= 0 && line < text.Length; line = NextLine(text, line))
        {
            var at = line;
            if (text[at] == '\uFEFF') at++;
            if (string.CompareOrdinal(text, at, table, 0, table.Length) != 0) continue;
            at = SkipSpaces(text, at + table.Length);
            if (at >= text.Length || text[at] != '=') continue;
            at = SkipSpaces(text, at + 1);
            if (at < text.Length && text[at] == '{') return at..End(text, at);
        }
        throw new AssetException($"tables.lua: не найдена таблица {table}");
    }

    public static string Replace(string text, string table, string body)
    {
        var range = Find(text, table);
        return string.Concat(text.AsSpan(0, range.Start.Value), body, text.AsSpan(range.End.Value));
    }

    /// <summary>Строки таблицы по имени в первом столбце. У повторов действует последняя, как в игре.</summary>
    public static Dictionary<string, string[]> Rows(string text, string table)
    {
        var result = new Dictionary<string, string[]>();
        var (start, length) = Find(text, table).GetOffsetAndLength(text.Length);
        List<string>? row = null;
        foreach (var token in Tokens(text, start + 1, start + length - 1))
        {
            if (token == "{") row = [];
            else if (token == "}") { result[Unquote(row![0])] = [.. row.Skip(1)]; row = null; }
            else if (token is not ("," or ";")) (row ?? throw new AssetException($"tables.lua: в таблице {table} лишнее {token}")).Add(token);
        }
        return result;
    }

    /// <summary>Имена из таблицы вида { ["имя"] = true }.</summary>
    public static HashSet<string> Members(string text, string table)
    {
        var (start, length) = Find(text, table).GetOffsetAndLength(text.Length);
        return [.. Tokens(text, start + 1, start + length - 1).Where(token => token[0] is '"' or '\'').Select(Unquote)];
    }

    public static string Quote(string value) => "\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";

    static string Unquote(string token) => token[1..^1].Replace("\\\"", "\"").Replace("\\\\", "\\");

    static int NextLine(string text, int from) { var at = text.IndexOf('\n', from); return at < 0 ? -1 : at + 1; }

    static int SkipSpaces(string text, int at) { while (at < text.Length && char.IsWhiteSpace(text[at])) at++; return at; }

    static int End(string text, int open)
    {
        var depth = 0;
        for (var at = open; at < text.Length;)
        {
            var next = Next(text, at);
            if (text[at] == '{') depth++;
            else if (text[at] == '}' && --depth == 0) return next;
            at = next;
        }
        throw new AssetException("tables.lua: у таблицы нет закрывающей скобки");
    }

    /// <summary>Где кончается строка, комментарий или знак, который начинается в at.</summary>
    static int Next(string text, int at)
    {
        if (text[at] is '"' or '\'')
        {
            var end = at + 1;
            while (end < text.Length && text[end] != text[at]) end += text[end] == '\\' ? 2 : 1;
            return Math.Min(end + 1, text.Length);
        }
        if (string.CompareOrdinal(text, at, "--", 0, 2) != 0) return at + 1;
        var closing = string.CompareOrdinal(text, at, "--[[", 0, 4) == 0 ? "]]" : "\n";
        var close = text.IndexOf(closing, at, StringComparison.Ordinal);
        return close < 0 ? text.Length : close + closing.Length;
    }

    static IEnumerable<string> Tokens(string text, int at, int end)
    {
        while (at < end)
        {
            var next = Next(text, at);
            if (char.IsWhiteSpace(text[at]) || text[at] == '-' && next > at + 1) { at = next; continue; }
            if (IsWord(text[at])) while (next < end && IsWord(text[next])) next++;
            yield return text[at..next];
            at = next;
        }
    }

    static bool IsWord(char symbol) => char.IsLetterOrDigit(symbol) || symbol is '.' or '-' or '+' or '_';

    public static bool SameValue(string a, string b) => a == b ||
        double.TryParse(a, NumberStyles.Float, CultureInfo.InvariantCulture, out var x) && double.TryParse(b, NumberStyles.Float, CultureInfo.InvariantCulture, out var y) && x == y;

    /// <summary>Тело таблицы: по строке на запись, концы строк как у автора.</summary>
    public static string Body(IEnumerable<string> rows)
    {
        var text = new StringBuilder("{\r\n-- Собрано из Assets, правки здесь пропадут при следующей сборке.\r\n");
        foreach (var row in rows) text.Append(row).Append(",\r\n");
        return text.Append('}').ToString();
    }
}
