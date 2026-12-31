using System.Buffers.Binary;

namespace EIRebuild64.AssetToolbox;

public enum MapObjectKind { Unit, Lever, Trap, Fire, Decoration }

/// <summary>Объект карты. Side это номер стороны из карты, Items это вещи моба: имя вещи из базы мода.</summary>
public sealed record MapObject(MapObjectKind Kind, uint Id, float X, float Y, string Name, string Model, string Prototype, int Side, string Quest, IReadOnlyList<string> Items);

/// <summary>
/// Файл карты .mob, только чтение. Он состоит из вложенных кусков: номер, длина вместе с этими восемью байтами, содержимое.
/// Номера кусков те же, что в Game/World/MapEditorChunkIDs.h.
/// </summary>
public sealed class MapFile
{
    const uint Root = 0xA000, Objects = 0xB000, PlainScript = 0xACCEECCA, CodedScript = 0xACCEECCB;

    static readonly Dictionary<uint, MapObjectKind> Kinds = new()
    {
        [0xBBBB0000] = MapObjectKind.Unit, [0xBBAC0000] = MapObjectKind.Lever, [0xBBAB0000] = MapObjectKind.Trap,
        [0xBBBF0000] = MapObjectKind.Fire, [0xB001] = MapObjectKind.Decoration,
    };

    // Оружие, доспех, вещи в мешке, быстрые, квестовые.
    static readonly uint[] ItemLists = [0xBBBB0008, 0xBBBB0009, 0xBBBB0003, 0xBBBB0006, 0xBBBB0005];

    public IReadOnlyList<MapObject> Items { get; }
    public string Script { get; }

    public MapFile(byte[] data, string title)
    {
        var parts = Chunks(data, title);
        var root = parts.FirstOrDefault(part => part.Id == Root).Data ?? throw new AssetException($"{title}: это не карта .mob");
        parts = Chunks(root, title);
        Items = [.. parts.Where(part => part.Id == Objects).SelectMany(part => Chunks(part.Data, title))
            .Where(part => Kinds.ContainsKey(part.Id)).Select(part => Read(Kinds[part.Id], part.Data, title))];
        Script = parts.FirstOrDefault(part => part.Id == CodedScript).Data is { } coded ? Decode(coded, title)
            : parts.FirstOrDefault(part => part.Id == PlainScript).Data is { } plain ? Tlv.String(plain) : "";
    }

    static MapObject Read(MapObjectKind kind, byte[] data, string title)
    {
        var fields = new Dictionary<uint, byte[]>();
        foreach (var (id, content) in Chunks(data, title)) fields.TryAdd(id, content);
        byte[] Field(uint id, int size) => fields.TryGetValue(id, out var value) && value.Length >= size ? value : throw new AssetException($"{title}: у объекта нет поля {id:X}");
        string Text(uint id) => fields.TryGetValue(id, out var value) ? Tlv.String(value) : "";
        var place = Field(0xB009, 8);
        return new(kind, BinaryPrimitives.ReadUInt32LittleEndian(Field(0xB002, 4)), BinaryPrimitives.ReadSingleLittleEndian(place), BinaryPrimitives.ReadSingleLittleEndian(place.AsSpan(4)),
            Text(0xB004), Text(0xB006), Text(0xBBBB0002), Field(0xB011, 1)[0], Text(0xB016),
            [.. ItemLists.Where(fields.ContainsKey).SelectMany(id => Names(fields[id], title))]);
    }

    /// <summary>Список вещей: число и куски с именами.</summary>
    static IEnumerable<string> Names(byte[] data, string title) => data.Length <= 4 ? [] : Chunks(data[4..], title).Select(part => Tlv.String(part.Data));

    static List<(uint Id, byte[] Data)> Chunks(byte[] data, string title)
    {
        var result = new List<(uint, byte[])>();
        for (var at = 0; at < data.Length;)
        {
            var length = data.Length - at < 8 ? 0 : BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(at + 4));
            if (length < 8 || length > data.Length - at) throw new AssetException($"{title}: повреждена карта, кусок длиной {length} не помещается");
            result.Add((BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(at)), data.AsSpan(at + 8, (int)length - 8).ToArray()));
            at += (int)length;
        }
        return result;
    }

    /// <summary>Скрипт в карте закрыт: первые четыре байта это начало ряда псевдослучайных чисел, с ним сложен каждый байт текста.</summary>
    static string Decode(byte[] data, string title)
    {
        if (data.Length < 4) throw new AssetException($"{title}: повреждён скрипт карты");
        var state = BinaryPrimitives.ReadUInt32LittleEndian(data);
        var text = data[4..];
        for (var at = 0; at < text.Length; at++)
        {
            state = unchecked(state * 214013 + 2531011);
            text[at] ^= (byte)(state >> 16);
        }
        return Tlv.String(text);
    }
}
