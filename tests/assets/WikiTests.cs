namespace EIRebuild64.Assets.Tests;

public sealed class WikiTests
{
    [Fact]
    public void InstallReplacesArticleAndPreservesExtraFiles()
    {
        using var work = new Workspace();
        var wiki = new WikiFiles(work.Assets);
        wiki.CopyTo(work.Mod);
        var folder = Path.Combine(work.Mod, "wiki");
        var article = Path.Combine(folder, "combat-log.md");
        var extra = Path.Combine(folder, "extra.md");
        File.WriteAllText(article, "правка");
        File.WriteAllText(extra, "заметки");
        wiki.CopyTo(work.Mod);
        Assert.Equal(File.ReadAllText(Path.Combine(work.Assets, "wiki", "combat-log.md")), File.ReadAllText(article));
        Assert.Equal("заметки", File.ReadAllText(extra));
        Assert.True(File.Exists(Path.Combine(folder, "combat-log.png")));
        Assert.True(File.Exists(Path.Combine(folder, "index.json")));
        Assert.True(File.Exists(Path.Combine(folder, "defense.md")));
    }

    [Fact]
    public void BrokenArticleLinkFailsBeforeInstall()
    {
        using var work = new Workspace();
        File.AppendAllText(Path.Combine(work.Assets, "wiki", "help.md"), "\n[Тест](missing.md)");
        Assert.Contains("missing.md", Assert.Throws<AssetException>(() => new WikiFiles(work.Assets)).Message);
    }

    [Fact]
    public void RejectsPageOutsideWiki()
    {
        using var work = new Workspace();
        var index = Path.Combine(work.Assets, "wiki", "index.json");
        File.WriteAllText(index, File.ReadAllText(index).Replace("help.md", "../help.md"));
        Assert.Contains("../help.md", Assert.Throws<AssetException>(() => new WikiFiles(work.Assets)).Message);
    }

    [Fact]
    public void MissingImageFailsBeforeInstall()
    {
        using var work = new Workspace();
        File.Delete(Path.Combine(work.Assets, "wiki", "combat-log.png"));
        Assert.Contains("combat-log.png", Assert.Throws<AssetException>(() => new WikiFiles(work.Assets)).Message);
    }
}
