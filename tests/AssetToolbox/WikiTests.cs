namespace EIRebuild64.AssetToolbox.Tests;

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
        Assert.Equal(File.ReadAllBytes(Path.Combine(work.Assets, "wiki", "background.png")),
            File.ReadAllBytes(Path.Combine(folder, "background.png")));
        Assert.True(File.Exists(Path.Combine(folder, "index.json")));
        Assert.True(File.Exists(Path.Combine(folder, "defense.md")));
    }

    [Fact]
    public void BackgroundIsOptionalButMustBePng()
    {
        using var work = new Workspace();
        var background = Path.Combine(work.Assets, "wiki", "background.png");
        File.Delete(background);
        new WikiFiles(work.Assets).CopyTo(work.Mod);
        Assert.False(File.Exists(Path.Combine(work.Mod, "wiki", "background.png")));
        File.WriteAllText(background, "broken");
        Assert.Contains("background.png", Assert.Throws<AssetException>(() => new WikiFiles(work.Assets)).Message);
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
    public void InstallsNestedPagesAndBothRelativeImages()
    {
        using var work = new Workspace();
        var root = Path.Combine(work.Assets, "wiki");
        var nested = Directory.CreateDirectory(Path.Combine(root, "guide", "combat")).FullName;
        var index = Path.Combine(root, "index.json");
        File.WriteAllText(index, File.ReadAllText(index).Replace("help.md", "guide/combat/help.md"));
        File.WriteAllText(Path.Combine(nested, "help.md"),
            "[Бой](../../combat-log.md)\n\n![Один](./one.png)\n\n![Два](../two.png)");
        File.Copy(Path.Combine(root, "combat-log.png"), Path.Combine(nested, "one.png"));
        File.Copy(Path.Combine(root, "combat-log.png"), Path.Combine(root, "guide", "two.png"));
        var log = Path.Combine(root, "combat-log.md");
        File.WriteAllText(log, File.ReadAllText(log).Replace("(help.md)", "(guide/combat/help.md)"));
        new WikiFiles(work.Assets).CopyTo(work.Mod);
        var installed = Path.Combine(work.Mod, "wiki", "guide");
        Assert.True(File.Exists(Path.Combine(installed, "combat", "help.md")));
        Assert.True(File.Exists(Path.Combine(installed, "combat", "one.png")));
        Assert.True(File.Exists(Path.Combine(installed, "two.png")));
    }

    [Theory]
    [InlineData("../other.png")]
    [InlineData("/other.png")]
    [InlineData("c:/other.png")]
    [InlineData("https://example.org/other.png")]
    public void RejectsExternalImage(string path)
    {
        using var work = new Workspace();
        File.AppendAllText(Path.Combine(work.Assets, "wiki", "help.md"), $"\n![Пример]({path})");
        Assert.Contains(path, Assert.Throws<AssetException>(() => new WikiFiles(work.Assets)).Message);
    }

    [Fact]
    public void MissingImageFailsBeforeInstall()
    {
        using var work = new Workspace();
        File.Delete(Path.Combine(work.Assets, "wiki", "combat-log.png"));
        Assert.Contains("combat-log.png", Assert.Throws<AssetException>(() => new WikiFiles(work.Assets)).Message);
    }
}
