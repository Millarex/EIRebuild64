namespace EIRebuild64.AssetToolbox;

/// <summary>Копит ошибки, чтобы показать их разом, а не по одной за запуск.</summary>
public sealed class Problems
{
    public List<string> Errors { get; } = [];
    public List<string> Warnings { get; } = [];

    public void Error(string where, string text) => Errors.Add($"{where}: {text}");
    public void Warn(string where, string text) => Warnings.Add($"{where}: {text}");

    public void ThrowIfAny()
    {
        if (Errors.Count > 0) throw new AssetException(Errors);
    }
}

public sealed class AssetException(IReadOnlyList<string> errors) : Exception(string.Join(Environment.NewLine, errors))
{
    public AssetException(string error) : this([error]) { }
    public IReadOnlyList<string> Errors { get; } = errors;
}
