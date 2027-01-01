using System.Text.RegularExpressions;

namespace EIRebuild64.AssetToolbox;

/// <summary>Форма брони из Assets. Outer защищает голову и корпус, Inner руки и ноги: база × доля по типу урона.</summary>
public sealed record ArmorForm(string Name, string Slot, string MaterialType, int Texture, float Weight, int Components, float[] Outer, float[] Inner, Asset Blueprint);

/// <summary>Вещи по имени вида «форма.материал[заклинания]».</summary>
public sealed partial class ItemCatalog
{
    [GeneratedRegex(@"\s*[\[{].*$")] private static partial Regex Suffix();

    readonly Dictionary<string, Asset> weapons, materials;
    readonly Dictionary<string, ArmorForm> armor = new(StringComparer.OrdinalIgnoreCase);

    public ItemCatalog(AssetSet assets)
    {
        weapons = assets["weapons"].ToDictionary(asset => asset.RowName, StringComparer.OrdinalIgnoreCase);
        materials = assets["materials"].ToDictionary(asset => asset.RowName, StringComparer.OrdinalIgnoreCase);
        foreach (var asset in assets["armor"])
        {
            var fields = asset.Values;
            float[] Absorption(string key)
            {
                var values = fields[key];
                return [.. Enumerable.Range(1, Fighter.Types).Select(type => values[0].GetSingle() * values[type].GetSingle())];
            }
            var form = new ArmorForm(asset.RowName, fields["type"].GetString()!, fields["materialType"].GetString()!,
                fields["texture"].GetInt32(), fields["weight"].GetSingle(), fields["components"].GetInt32(),
                Absorption("outer"), Absorption("inner"), asset);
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
