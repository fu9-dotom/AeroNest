# Build the Windows x64 extractor from a fresh scripts/Package.ps1 output.
# Requires PowerShell 7 and the Windows .NET Framework 4.x C# compiler.
#Requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$PackageDirectory,
    [Parameter(Mandatory)][string]$BuildDirectory
)
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $PackageDirectory).FullName.TrimEnd('\')
$build = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory)
if ((Test-Path -LiteralPath $build) -or $build.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Choose a new build directory outside the package.'
}
$framework = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319'
$csc = Join-Path $framework 'csc.exe'
if (!(Test-Path -LiteralPath $csc -PathType Leaf)) { throw 'Missing .NET Framework x64 C# compiler.' }
function Digest([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash }

# Only ship files from the manifest, never the contents of a live installation.
$manifest = Join-Path $root 'manifest.json'
$meta = Get-Content -LiteralPath $manifest -Raw -Encoding UTF8 | ConvertFrom-Json
$version = $meta.version
if ($meta.application -cne 'AeroNest' -or $meta.platform -cne 'windows-x64' -or $version -notmatch '^\d+\.\d+\.\d+$') {
    throw 'Invalid AeroNest package.'
}
$code = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'Package.cs'))
if (!$code.Contains('const string Version = "' + $version + '";') -or
    (Get-Item -LiteralPath "$root\AeroNest.exe").VersionInfo.ProductVersion -ne $version) {
    throw 'Use the extractor source for the same version as the application.'
}
$files = @{ 'manifest.json' = (Digest $manifest) }
foreach ($entry in $meta.files.PSObject.Properties) {
    $name = $entry.Name
    if ($name -notmatch '^[a-zA-Z0-9_+.-][a-zA-Z0-9_+./-]{0,119}$' -or
        $name -match '(\.\.|//|/$|^(data|tests?|reports|backup)/|^joint-layout|^\.|\.(lnk|cache|pdb|log|db|jsonl|zip)$)' -or
        $entry.Value -cnotmatch '^[A-F0-9]{64}$') { throw "Unexpected package entry: $name" }
    $files.Add($name, $entry.Value)
}
$actual = @(Get-ChildItem -LiteralPath $root -Force -Recurse)
if (($actual | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }) -or
    (Test-Path -LiteralPath "$root\data") -or @($actual | Where-Object { !$_.PSIsContainer }).Count -ne $files.Count) {
    throw 'Use a clean, unmodified package directory (no data or links).'
}
foreach ($name in 'AeroNest.exe','app.ico','NativeCardsV3Bridge.dll','platforms/qwindows.dll') {
    if (!$files.ContainsKey($name)) { throw "Missing runtime file: $name" }
}
foreach ($name in $files.Keys) {
    if ((Digest (Join-Path $root $name)) -cne $files[$name]) { throw "Hash mismatch: $name" }
}

[void][IO.Directory]::CreateDirectory($build)
$payload = Join-Path $build 'payload.zip'
$index = Join-Path $build 'files.txt'
$source = Join-Path $build 'Package.cs'
$output = Join-Path $build "AeroNest-$version-Win11-x64.exe"
$names = @($files.Keys | Sort-Object)
[IO.File]::WriteAllLines($index, [string[]]($names | ForEach-Object { $files[$_] + '  ' + $_ }), [Text.Encoding]::ASCII)
$zip = [IO.Compression.ZipFile]::Open($payload, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($name in $names) {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $root $name), $name)
    }
} finally { $zip.Dispose() }

# Bind the wrapper and its index to these exact compressed and uncompressed bytes.
$zip = [IO.Compression.ZipFile]::OpenRead($payload)
$total = 0L
try {
    foreach ($entry in $zip.Entries) {
        $stream = $entry.Open()
        try { $hash = (Get-FileHash -Algorithm SHA256 -InputStream $stream).Hash }
        finally { $stream.Dispose() }
        if ($files[$entry.FullName] -cne $hash) { throw "Archive mismatch: $($entry.FullName)" }
        $total += $entry.Length
    }
    if ($zip.Entries.Count -ne $files.Count) { throw 'Incomplete archive.' }
} finally { $zip.Dispose() }
$code = $code -creplace 'const string ZipSha = "[A-F0-9]{64}";', ('const string ZipSha = "' + (Digest $payload) + '";')
$code = $code -creplace 'const long RawBytes = \d+;', ('const long RawBytes = ' + $total + ';')
$code = $code -creplace 'const int FileCount = \d+;', ('const int FileCount = ' + $files.Count + ';')
[IO.File]::WriteAllText($source, $code, [Text.UTF8Encoding]::new($false))
$icon = Join-Path $root 'app.ico'
$options = @('/nologo','/noconfig','/nostdlib+','/target:winexe','/platform:x64','/optimize+',
    '/debug-','/warn:4','/warnaserror+','/codepage:65001',"/out:$output","/win32icon:$icon",
    "/win32manifest:$PSScriptRoot\portable.manifest","/resource:$payload,AeroNest.Portable.zip",
    "/resource:$index,AeroNest.Files","/resource:$icon,AeroNest.Icon")
foreach ($lib in 'mscorlib','System','System.Core','System.Windows.Forms','System.Drawing','System.IO.Compression') {
    $options += "/reference:$framework\$lib.dll"
}
$priorTemp, $priorTmp = $env:TEMP, $env:TMP
try {
    $env:TEMP = $env:TMP = $build
    & $csc @options $source "$PSScriptRoot\Window.cs"
    if ($LASTEXITCODE) { throw "C# compiler failed: $LASTEXITCODE" }
} finally { $env:TEMP = $priorTemp; $env:TMP = $priorTmp }
if ((Get-Item -LiteralPath $output).VersionInfo.ProductVersion -ne $version) { throw 'Invalid output version.' }
Get-FileHash -LiteralPath $output -Algorithm SHA256
