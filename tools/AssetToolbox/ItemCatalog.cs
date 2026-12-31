using System.Buffers.Binary;
using System.Text.RegularExpressions;

namespace EIRebuild64.AssetToolbox;

/// <summary>Форма брони из базы автора. Броня ещё не переехала в Assets. Outer защищает голову и корпус, Inner руки и ноги: база × доля по типу урона.</summary>
public sealed record ArmorForm(string Name, string Slot, string MaterialType, int Texture, float Weight, int Components, float[] Outer, float[] Inner);

/// <summary>Вещи по имени вида «форма.материал[заклинания]».</summary>
public sealed partial class ItemCatalog
{
    [GeneratedRegex(@"\s*[\[{].*$")] private static partial Regex Suffix();

    const byte Armor = 3;
    readonly Dictionary<string, Asset> weapons, materials;
    readonly Dictionary<string, ArmorForm> armor = new(StringComparer.OrdinalIgnoreCase);

    public ItemCatalog(AssetSet assets, byte[] authorItems)
    {
        weapons = assets["weapons"].ToDictionary(asset => asset.RowName, StringComparer.OrdinalIgnoreCase);
        materials = assets["materials"].ToDictionary(asset => asset.RowName, StringComparer.OrdinalIgnoreCase);
        foreach (var (_, data) in new Database(authorItems).Table(Armor))
        {
            var fields = Tlv.Read(data).ToDictionary(field => field.Id, field => field.Data);
            int Whole(byte field) => BinaryPrimitives.ReadInt32LittleEndian(fields[field]);
            // Число защиты, за ним доли семи типов урона.
            float[] Absorption(byte field) => [.. Enumerable.Range(1, Fighter.Types).Select(type => BinaryPrimitives.ReadSingleLittleEndian(fields[field]) * BinaryPrimitives.ReadSingleLittleEndian(fields[field].AsSpan(type * 4)))];
            var form = new ArmorForm(Tlv.String(fields[0]), Tlv.String(fields[1]), Tlv.String(fields[3]), Whole(5), BinaryPrimitives.ReadSingleLittleEndian(fields[8]), Whole(13), Absorption(21), Absorption(22));
            armor.TryAdd(form.Name, form);
        }
    }

    public static string WithoutSpells(string name) => Suffix().Replace(name, "").Trim();

    public (Asset Form, Asset Material)? Weapon(string name) => Split(name) is var (form, material) && weapons.TryGetValue(form, out var found) && material is not null ? (found, material) : null;
    public (ArmorForm Form, Asset Material)? Wear(string name) => Split(name) is var (form, material) && armor.TryGetValue(form, out var found) && material is not null ? (found, material) : null;
    public Asset? Material(string name) => materials.GetValueOrDefault(name);

    (string Form, Asset? Material) Split(string name)
    {
        var parts = WithoutSpells(name).Split('.', 2);
        return (parts[0], parts.Length > 1 ? Material(parts[1]) : null);
    }
}
