#requires -Version 5.1
# Local build IO. Compare bytes, preserve unchanged timestamps, reject links.
function Hash-File([string]$path) {
    $stream=[IO.File]::OpenRead($path);$sha=[Security.Cryptography.SHA256]::Create()
    try { ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace('-','').ToLowerInvariant() }
    finally {$stream.Dispose();$sha.Dispose()}
}
function Get-BuildFiles([string]$Root) {
    $directory=[IO.DirectoryInfo]::new($Root)
    if($directory.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Build directory is a link: $Root"}
    foreach($entry in $directory.EnumerateFileSystemInfos()) {
        if($entry.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Build input is a link: $($entry.FullName)"}
        if($entry -is [IO.DirectoryInfo]){Get-BuildFiles $entry.FullName}else{$entry}
    }
}
function Resolve-BuildChild([string]$Root,[string]$Relative,[Collections.Generic.HashSet[string]]$CheckedDirectories) {
    $rootPath=[IO.Path]::GetFullPath($Root).TrimEnd('\')
    $path=[IO.Path]::GetFullPath([IO.Path]::Combine($rootPath,$Relative))
    if(!$path.StartsWith($rootPath+'\',[StringComparison]::OrdinalIgnoreCase)){throw "Build path escapes root: $Relative"}
    $ancestor=$path;$leaf=$true
    while($ancestor){
        if(!$leaf -and $null -ne $CheckedDirectories -and $CheckedDirectories.Contains($ancestor)){break}
        $attributes=$null
        try{$attributes=[IO.File]::GetAttributes($ancestor)}catch [IO.FileNotFoundException]{}catch [IO.DirectoryNotFoundException]{}
        if($null -ne $attributes -and ($attributes -band [IO.FileAttributes]::ReparsePoint)){throw "Build path is a link: $ancestor"}
        if(!$leaf -and $null -ne $CheckedDirectories -and [IO.Directory]::Exists($ancestor)){$null=$CheckedDirectories.Add($ancestor)}
        $ancestor=[IO.Path]::GetDirectoryName($ancestor);$leaf=$false
    }
    $path
}
function Copy-BuildFile([string]$Source,[string]$Destination) {
    if([IO.File]::Exists($Destination) -and ([IO.FileInfo]::new($Source)).Length -eq ([IO.FileInfo]::new($Destination)).Length -and
       (Hash-File $Source) -ceq (Hash-File $Destination)){return $false}
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Destination))
    [IO.File]::Copy($Source,$Destination,$true)
    [IO.File]::SetLastWriteTimeUtc($Destination,[datetime]::UtcNow)
    return $true
}
function Copy-BuildTree([string]$Source,[string]$Destination) {
    $checked=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach($file in Get-BuildFiles $Source){
        $relative=$file.FullName.Substring($Source.TrimEnd('\','/').Length+1)
        $null=Copy-BuildFile $file.FullName (Resolve-BuildChild $Destination $relative $checked)
    }
}
