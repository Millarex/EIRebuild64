using System.Buffers.Binary;

namespace EIRebuild64.AssetToolbox;

/// <summary>
/// Архив RES, им же устроены карты высот .mpr. В начале четыре числа: метка, число файлов, место таблицы, длина имён.
/// Запись таблицы 22 байта: метка имени, размер, место, время, длина имени (два байта), место имени.
/// </summary>
public sealed class ResArchive
{
    const uint Signature = 0x019CE23C;
    readonly byte[] data;
    readonly Dictionary<string, (int Offset, int Size)> files = new(StringComparer.OrdinalIgnoreCase);

    public ResArchive(byte[] data, string title)
    {
        this.data = data;
        if (data.Length < 16 || BinaryPrimitives.ReadUInt32LittleEndian(data) != Signature) throw new AssetException($"{title}: это не архив RES");
        var (count, table) = (Number(4), Number(8));
        var names = table + count * 22L;
        if (count < 0 || table < 16 || names > data.Length) throw new AssetException($"{title}: таблица архива выходит за конец файла");
        for (var at = table; at < names; at += 22)
        {
            var (size, offset, length, name) = (Number(at + 4), Number(at + 8), BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan(at + 16)), Number(at + 18));
            if (size < 0 || offset < 0 || name < 0 || (long)offset + size > data.Length || names + name + length > data.Length)
                throw new AssetException($"{title}: запись {(at - table) / 22} выходит за конец файла");
            files.TryAdd(Tlv.Text.GetString(data, (int)names + name, length), (offset, size));
        }
    }

    public IEnumerable<(string Name, int Size)> Files => files.Select(file => (file.Key, file.Value.Size));

    public byte[]? Find(string name) => files.TryGetValue(name, out var file) ? data.AsSpan(file.Offset, file.Size).ToArray() : null;

    int Number(int at) => BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(at));
}
