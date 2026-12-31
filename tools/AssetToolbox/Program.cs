using System.Diagnostics;
using EIRebuild64.AssetToolbox;

// Утилита данных игры. Описание: docs/architecture/game-data.md.
const string Usage = $"""
    Утилита данных игры. Команды:
      build              проверить Assets и собрать в build/ базы, tables.lua и wiki/
      check              только проверить, ничего не записывать
      diff               показать, чем наши данные отличаются от файлов автора мода
      install папка      собрать и поставить в папку мода
      remove папка       убрать наши данные из папки мода, вернётся база мода
    {EnemyCommands.Usage}
    {InspectCommands.Usage}
    Ключ --root папка задаёт репозиторий, если команда запущена не из него.
    """;

try
{
    var arguments = args.ToList();
    if (arguments.Count > 0 && InspectCommands.Knows(arguments[0]))
    {
        Console.Write(InspectCommands.Run(arguments[0], arguments[1..]));
        return 0;
    }
    var root = FindRoot(arguments);
    var command = arguments.FirstOrDefault() ?? "";
    var needsFolder = command is "install" or "remove";
    var aboutEnemy = command is "enemy" or "suggest";
    if (!aboutEnemy && (command is not ("build" or "check" or "diff" or "install" or "remove") || arguments.Count != (needsFolder ? 2 : 1)))
    {
        Console.Error.WriteLine(Usage);
        return 2;
    }
    if (command == "remove")
    {
        Console.WriteLine(new ModFolder(ModPath(arguments[1])).Remove() ? "Наши данные убраны, игра возьмёт базу мода." : "Наших данных в папке мода нет, игра берёт базу мода.");
        return 0;
    }

    var clock = Stopwatch.StartNew();
    var folder = Path.Combine(root, "Assets");
    var wiki = new WikiFiles(folder);
    var problems = new Problems();
    var assets = new AssetSet(folder, problems);
    var author = new AuthorFiles(folder);
    if (aboutEnemy)
    {
        // До сборки: она заменяет слои готовыми числами.
        Console.Write(new EnemyCommands(assets, author).Run(command, arguments[1..]));
        return 0;
    }
    var output = new Builder(assets, author, problems).Build();
    foreach (var warning in problems.Warnings) Console.WriteLine($"ВНИМАНИЕ: {warning}");

    var stale = Schema.Files(assets.Properties).Select(file => (Path: Path.Combine(folder, "_schema", file.File), file.Text))
        .Where(file => !File.Exists(file.Path) || File.ReadAllText(file.Path) != file.Text).ToArray();
    if (command == "check")
    {
        if (stale.Length > 0 || assets.RowsChanged) throw new AssetException("Схемы или список строк устарели. Запустите build и сохраните изменения в Git");
    }
    else if (command != "diff")
    {
        foreach (var (path, text) in stale) { Directory.CreateDirectory(Path.GetDirectoryName(path)!); File.WriteAllText(path, text); }
        if (assets.RowsChanged)
        {
            assets.SaveRows();
            Console.WriteLine("Новые записи получили номера строк. Сохраните Assets/_lock/rows.json в Git вместе с ними.");
        }
        var target = Path.Combine(root, "build");
        Directory.CreateDirectory(target);
        foreach (var (name, data) in output.Files) File.WriteAllBytes(Path.Combine(target, name), data);
        wiki.CopyTo(target);
    }
    Console.WriteLine($"Видов {assets["species"].Count}, врагов и людей {assets["prefabs"].Count}, материалов {assets["materials"].Count}, форм оружия {assets["weapons"].Count}, рудных жил {assets.Veins.Count}. Ошибок нет, {clock.Elapsed.TotalSeconds:0.0} с.");

    if (command is "diff" or "install")
    {
        var changes = Comparison.Run(assets, author, output);
        if (command == "diff") foreach (var change in changes) Console.WriteLine("  " + change);
        if (command == "diff") foreach (var vein in assets.Veins) Console.WriteLine($"  {vein.Location} ({vein.Map}), камень {vein.Object}: теперь жила, {vein.Material.Name} {vein.Amount}");
        if (command == "diff") foreach (var reward in assets.Rewards) Console.WriteLine($"  {reward.Quest}, разговор {reward.Briefing}: дают чертёж, {reward.Blueprint.Name}");
        if (command == "diff")
            foreach (var group in assets["prefabs"].GroupBy(asset => assets.Rules.Damage(asset)).OrderBy(group => group.Key))
                Console.WriteLine($"  Урон {group.Key:0.##}% от записанного: {string.Join(", ", group.Select(asset => asset.Species!.Name).Distinct().Take(8))}, всего врагов и людей {group.Count()}");
        Console.WriteLine(changes.Count == 0 ? $"Все значения те же, что в моде {AuthorFiles.Version}." : $"Отличий от мода {AuthorFiles.Version}: {changes.Count}.{(command == "diff" ? "" : " Список покажет команда diff.")}");
    }
    if (command == "install")
    {
        var mod = ModPath(arguments[1]);
        new ModFolder(mod).Install(output, author);
        wiki.CopyTo(mod);
        Console.WriteLine("Данные установлены. Штатные файлы в wiki обновлены, остальные файлы справочника сохранены.");
    }
    return 0;
}
catch (AssetException error)
{
    Console.Error.WriteLine($"Ошибок: {error.Errors.Count}");
    foreach (var text in error.Errors.Take(50)) Console.Error.WriteLine("  " + text);
    if (error.Errors.Count > 50) Console.Error.WriteLine($"  и ещё {error.Errors.Count - 50}");
    return 1;
}
catch (Exception error) when (error is IOException or UnauthorizedAccessException)
{
    Console.Error.WriteLine($"Не удалось прочитать или записать файл. {error.Message}");
    return 1;
}

static string ModPath(string path) => Directory.Exists(path) ? Path.GetFullPath(path) : throw new AssetException($"Папка мода не найдена: {path}");

static string FindRoot(List<string> arguments)
{
    var at = arguments.IndexOf("--root");
    if (at >= 0 && at + 1 < arguments.Count)
    {
        var root = Path.GetFullPath(arguments[at + 1]);
        arguments.RemoveRange(at, 2);
        return root;
    }
    for (var folder = new DirectoryInfo(Environment.CurrentDirectory); folder is not null; folder = folder.Parent)
        if (File.Exists(Path.Combine(folder.FullName, "Assets", "properties.json"))) return folder.FullName;
    throw new AssetException("Не найдена папка Assets. Запустите команду из репозитория или укажите --root");
}
