param([Parameter(Mandatory)][string]$QtRoot,[Parameter(Mandatory)][string]$BuildDirectory,[Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop';$root=Split-Path -Parent $PSScriptRoot
$QtRoot=[IO.Path]::GetFullPath($QtRoot);$BuildDirectory=[IO.Path]::GetFullPath($BuildDirectory);$Destination=[IO.Path]::GetFullPath($Destination)
$env:TEMP=Join-Path ([IO.Path]::GetFullPath($BuildDirectory)) 'temp';$env:TMP=$env:TEMP;[void][IO.Directory]::CreateDirectory($env:TEMP)
if(Test-Path -LiteralPath $Destination){throw 'Choose a NEW destination; existing releases are never overwritten.'}
$out=Join-Path $BuildDirectory 'Release';$deploy=Join-Path $QtRoot 'bin/windeployqt.exe'
if(!(Test-Path -LiteralPath $deploy)){throw 'Qt windeployqt.exe is required.'}
$productionFiles='AeroNest.exe','AeroNestStatus.exe','NativeCardsV3Bridge.dll','NativeLayoutUtility.exe','ElaWidgetTools.dll'
foreach($name in $productionFiles){if(!(Test-Path -LiteralPath (Join-Path $out $name))){throw ('Missing production build output: '+$name)}}
[void][IO.Directory]::CreateDirectory($Destination)
foreach($name in $productionFiles){Copy-Item -LiteralPath (Join-Path $out $name) -Destination $Destination}
$env:PATH=(Join-Path $QtRoot 'bin')+';'+$env:PATH
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if(!$env:VCINSTALLDIR -and (Test-Path -LiteralPath $vswhere)){$vs=(& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath|Select-Object -First 1);if($vs){$env:VCINSTALLDIR=Join-Path $vs 'VC'}}
& $deploy --release --no-translations --dir $Destination (Join-Path $Destination 'AeroNest.exe')
if($LASTEXITCODE){exit $LASTEXITCODE}
# Native system TLS for the optional city lookup; do not rely on the Qt SDK's plugin path.
foreach($part in 'Qt6Network.dll','Qt6Svg.dll','tls/qschannelbackend.dll'){
 if(!(Test-Path -LiteralPath (Join-Path $Destination $part))){throw "Missing Qt runtime: $part"}
}
# windeployqt may copy the redistributable installer rather than app-local
# DLLs. A portable ZIP needs the release x64 CRT beside the executable.
$crtBase=Join-Path $env:VCINSTALLDIR 'Redist/MSVC'
$crt=Get-ChildItem -LiteralPath $crtBase -Directory|Where-Object {$_.Name -match '^\d+\.\d+\.\d+$'}|Sort-Object {[version]$_.Name} -Descending|ForEach-Object {Get-ChildItem -Path (Join-Path $_.FullName 'x64/Microsoft.VC*.CRT') -Directory}|Select-Object -First 1
if(!$crt){throw 'Install the VS 2022 C++ x64 redistributable files before packaging.'}
foreach($file in Get-ChildItem -LiteralPath $crt.FullName -File -Filter '*.dll'){Copy-Item -LiteralPath $file.FullName -Destination $Destination}
$installer=Join-Path $Destination 'vc_redist.x64.exe';if(Test-Path -LiteralPath $installer){Remove-Item -LiteralPath $installer}
# Windows supplies ICU. Do not redistribute this machine's Windows forwarder.
$icu=Join-Path $Destination 'icuuc.dll';$systemIcu=Join-Path ([Environment]::SystemDirectory) 'icuuc.dll'
if((Test-Path -LiteralPath $icu) -and (Test-Path -LiteralPath $systemIcu) -and (Get-FileHash -LiteralPath $icu).Hash -ceq (Get-FileHash -LiteralPath $systemIcu).Hash){Remove-Item -LiteralPath $icu}
Copy-Item -LiteralPath (Join-Path $root 'resources/app.ico') -Destination (Join-Path $Destination 'app.ico')
$publicDocs=@(
 'README.md','CHANGELOG.md','resources/AeroNest.svg',
 'docs/USAGE.md','docs/BUILD.md','docs/CODEX.md','docs/TRANSLATION.md',
 'docs/images/desktop.png','docs/images/tabs.png','docs/images/appearance.png',
 'docs/images/studio.png','docs/images/island-scale.png','docs/images/island.png','docs/images/tools.png',
 'docs/images/usage.png','docs/images/components.png',
 'docs/images/formation.png','docs/images/history.png','docs/images/costs.png'
)
foreach($name in $publicDocs){
 $to=Join-Path $Destination $name
 [void][IO.Directory]::CreateDirectory((Split-Path -Parent $to))
 Copy-Item -LiteralPath (Join-Path $root $name) -Destination $to
}
Copy-Item -LiteralPath (Join-Path $root 'THIRD-PARTY-NOTICES.md') -Destination $Destination
Copy-Item -LiteralPath (Join-Path $root 'LICENSES') -Destination $Destination -Recurse
$webLicense=Join-Path $BuildDirectory 'webview/LICENSE.txt'
if(Test-Path -LiteralPath $webLicense){Copy-Item -LiteralPath $webLicense -Destination (Join-Path $Destination 'LICENSES/WebView2.txt')}
$elaLicenses=Join-Path $Destination 'LICENSES/ElaWidgetTools';$fluentLicenses=Join-Path $Destination 'LICENSES/FluentSystemIcons'
[void][IO.Directory]::CreateDirectory($elaLicenses);[void][IO.Directory]::CreateDirectory($fluentLicenses)
Copy-Item -LiteralPath (Join-Path $root 'third_party/ElaWidgetTools/LICENSE') -Destination $elaLicenses
Copy-Item -LiteralPath (Join-Path $root 'third_party/ElaWidgetTools/UPSTREAM.md') -Destination $elaLicenses
foreach($name in 'LICENSE.txt','SOURCE.txt'){Copy-Item -LiteralPath (Join-Path $root ('third_party/ElaWidgetTools/Image/Fluent/'+$name)) -Destination $fluentLicenses}
Copy-Item -LiteralPath (Join-Path $root 'scripts/Check-AeroNest.ps1') -Destination $Destination
Copy-Item -LiteralPath (Join-Path $root 'scripts/Check-AeroNest.cmd') -Destination $Destination
[IO.File]::WriteAllText((Join-Path $Destination 'qt.conf'),"[Paths]`r`nPrefix=.`r`nPlugins=.`r`n",[Text.Encoding]::ASCII)
$files=[ordered]@{}
foreach($p in Get-ChildItem -LiteralPath $Destination -File -Recurse){$relative=$p.FullName.Substring([IO.Path]::GetFullPath($Destination).TrimEnd('\').Length+1).Replace('\','/');$files[$relative]=(Get-FileHash -LiteralPath $p.FullName).Hash}
[ordered]@{application='AeroNest';version='1.0.0';platform='windows-x64';files=$files}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $Destination 'manifest.json') -Encoding UTF8
'PACKAGE=PASS PERSONAL_CONFIGURATION=NONE EXISTING_RELEASES=UNCHANGED'
