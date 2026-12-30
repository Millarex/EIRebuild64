namespace EIRebuild64.Assets;

public sealed class WikiFiles
{
    readonly string source;
    static readonly string[] Files = ["combat-log.md", "combat-log.png"];

    public WikiFiles(string assets)
    {
        source = Path.Combine(assets, "wiki");
        foreach (var name in Files)
        {
            var file = new FileInfo(Path.Combine(source, name));
            if (!file.Exists || file.Length == 0)
                throw new AssetException($"Отсутствует или пуст файл wiki/{name}");
        }
    }

    public void CopyTo(string folder)
    {
        var target = Directory.CreateDirectory(Path.Combine(folder, "wiki"));
        if (target.Attributes.HasFlag(FileAttributes.ReparsePoint))
            throw new AssetException("Папка wiki не должна быть ссылкой");
        foreach (var name in Files)
        {
            var file = new FileInfo(Path.Combine(target.FullName, name));
            if (file.LinkTarget != null)
                throw new AssetException($"Файл wiki/{name} не должен быть ссылкой");
            File.Copy(Path.Combine(source, name), file.FullName, true);
        }
    }
}
