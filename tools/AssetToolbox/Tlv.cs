using System.Buffers.Binary;
using System.Text;

namespace EIRebuild64.AssetToolbox;

/// <summary>
/// Формат баз units.udb и items.idb: узел это номер (байт), длина и содержимое, внутри могут лежать такие же узлы.
/// Короткая длина занимает байт (длина * 2), длинная четыре байта (длина * 2 + 1).
/// </summary>
public static class Tlv
{
    public static readonly Encoding Text = CreateText();

    public static List<(byte Id, byte[] Data)> Read(ReadOnlySpan<byte> data)
    {
        var result = new List<(byte, byte[])>();
        while (data.Length > 0)
        {
            var (id, length, header) = Header(data);
            result.Add((id, data.Slice(header, length).ToArray()));
            data = data[(header + length)..];
        }
        return result;
    }

    public static (byte Id, int Length, int Header) Header(ReadOnlySpan<byte> data) => (data[1] & 1) == 0
        ? (data[0], data[1] >> 1, 2)
        : (data[0], checked((int)(BinaryPrimitives.ReadUInt32LittleEndian(data[1..]) >> 1)), 5);

    public static void Write(Stream output, byte id, ReadOnlySpan<byte> data)
    {
        output.WriteByte(id);
        if (data.Length < 128) output.WriteByte((byte)(data.Length << 1));
        else
        {
            Span<byte> length = stackalloc byte[4];
            BinaryPrimitives.WriteUInt32LittleEndian(length, checked((uint)data.Length << 1 | 1));
            output.Write(length);
        }
        output.Write(data);
    }

    public static byte[] Write(IEnumerable<(byte Id, byte[] Data)> nodes)
    {
        var output = new MemoryStream();
        foreach (var (id, data) in nodes) Write(output, id, data);
        return output.ToArray();
    }

    public static byte[] String(string value) => [.. Text.GetBytes(value), 0];

    public static string String(ReadOnlySpan<byte> data) => Text.GetString(data.Length > 0 && data[^1] == 0 ? data[..^1] : data);

    static Encoding CreateText()
    {
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        return Encoding.GetEncoding(1251, EncoderFallback.ExceptionFallback, DecoderFallback.ExceptionFallback);
    }
}

/// <summary>Файл базы: таблицы из записей и короткий хвост после них, который сохраняется как есть.</summary>
public sealed class Database
{
    readonly byte rootId;
    readonly byte[] tail;
    readonly SortedDictionary<byte, List<(byte Id, byte[] Data)>> tables = [];

    public Database(byte[] file)
    {
        var (id, length, header) = Tlv.Header(file);
        rootId = id;
        tail = file[(header + length)..];
        foreach (var (table, data) in Tlv.Read(file.AsSpan(header, length))) tables.Add(table, Tlv.Read(data));
    }

    public IReadOnlyList<(byte Id, byte[] Data)> Table(byte table) => tables[table];

    public IEnumerable<string> Names(byte table) =>
        tables[table].Select(record => Tlv.String(Tlv.Read(record.Data).First(field => field.Id == 0).Data));

    /// <summary>Заменяет содержимое таблицы. Номер узла записи берётся у прежних записей: он у всех одинаков.</summary>
    public void Replace(byte table, IEnumerable<byte[]> records)
    {
        var id = tables[table][0].Id;
        tables[table] = [.. records.Select(record => (id, record))];
    }

    public byte[] Save()
    {
        var output = new MemoryStream();
        Tlv.Write(output, rootId, Tlv.Write(tables.Select(table => (table.Key, Tlv.Write(table.Value)))));
        output.Write(tail);
        return output.ToArray();
    }
}
