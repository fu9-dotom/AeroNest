param([Parameter(Mandatory)][string]$QtRoot,[string]$BuildDirectory='',[string]$CMake='cmake')
$ErrorActionPreference='Stop';$root=Split-Path -Parent $PSScriptRoot
if(!$BuildDirectory){$BuildDirectory=Join-Path $root 'build'}
$QtRoot=[IO.Path]::GetFullPath($QtRoot);$BuildDirectory=[IO.Path]::GetFullPath($BuildDirectory)
if(!(Test-Path -LiteralPath (Join-Path $QtRoot 'lib/cmake/Qt6WidgetsPrivate/Qt6WidgetsPrivateConfig.cmake'))){throw 'Qt 6.10.3 MSVC 2022 x64 SDK with Widgets private development headers is required.'}
$env:TEMP=Join-Path ([IO.Path]::GetFullPath($BuildDirectory)) 'temp';$env:TMP=$env:TEMP;[void][IO.Directory]::CreateDirectory($env:TEMP)
# Ela is built from third_party/ together with the three AeroNest production targets.
& $CMake -S $root -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot"
if($LASTEXITCODE){exit $LASTEXITCODE}
& $CMake --build $BuildDirectory --config Release
exit $LASTEXITCODE
