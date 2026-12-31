namespace EIRebuild64.AssetToolbox;

/// <summary>Награда, которой нет в моде: чертёж оружия за разговор.</summary>
public sealed record QuestReward(string Quest, string Briefing, Asset Blueprint);

// Задания лежат по одному в файле: quests/<имя>.json. Пока здесь только награды, сами задания остаются в моде.
public sealed partial class AssetSet
{
    readonly List<QuestReward> rewards = [];

    public IReadOnlyList<QuestReward> Rewards => rewards;

    void LoadRewards()
    {
        var folder = Path.Combine(root, "quests");
        if (!Directory.Exists(folder)) return;
        foreach (var path in Directory.EnumerateFiles(folder, "*.json").Order(StringComparer.Ordinal))
        {
            var file = $"quests/{Path.GetFileName(path)}";
            if (Open(path) is not { } document) continue;
            CheckKeys(document, file, "$schema", "name", "note", "rewards");
            if (Text(document, "name") is not { } quest) { problems.Error(file, "нет названия задания name"); continue; }
            foreach (var item in Items(document, "rewards"))
            {
                CheckKeys(item, file, "briefing", "blueprint", "note");
                var briefing = Text(item, "briefing");
                var reference = Text(item, "blueprint") ?? "";
                var weapon = assets["weapons"].FirstOrDefault(asset => asset.Id == SplitReference(reference).Item2);
                if (string.IsNullOrEmpty(briefing)) problems.Error(file, "нет разговора briefing, за который дают награду");
                else if (weapon is null) problems.Error(file, $"blueprint \"{reference}\" никуда не ведёт. Нужна ссылка вида \"Подпись | GUID\" на оружие из items/weapons.json");
                else rewards.Add(new(quest, briefing, weapon));
            }
        }
    }
}
