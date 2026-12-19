param([string]$Report='')
$ErrorActionPreference='Stop';$root=$PSScriptRoot
if(!(Test-Path -LiteralPath (Join-Path $root 'AeroNest.exe'))){throw 'Run the copy of this script located beside AeroNest.exe in the release package.'}
if(![Environment]::Is64BitProcess){throw 'Run with 64-bit Windows PowerShell.'}
$manifest=Get-Content -LiteralPath (Join-Path $root 'manifest.json') -Raw -Encoding UTF8|ConvertFrom-Json
if($manifest.application -cne 'AeroNest'){throw 'PACKAGE_KIND'}
foreach($entry in $manifest.files.PSObject.Properties){
 if($entry.Name -notmatch '^[A-Za-z0-9_. /-]+$' -or $entry.Name -match '(^|/)\.\.(/|$)'){throw 'PACKAGE_PATH'}
 $path=Join-Path $root $entry.Name;if(!(Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path).Hash -cne $entry.Value){throw ('PACKAGE_FILE_CHANGED: '+$entry.Name)}
}
if(!$Report){$diagnostics=Join-Path $root 'diagnostics';[void][IO.Directory]::CreateDirectory($diagnostics);$Report=Join-Path $diagnostics ('AeroNest-preflight-'+[Guid]::NewGuid().ToString('N')+'.json')}
$temp=Join-Path $root 'temp';[void][IO.Directory]::CreateDirectory($temp);$env:TEMP=$temp;$env:TMP=$temp
$Report=[IO.Path]::GetFullPath($Report)
if(Test-Path -LiteralPath $Report){throw 'Choose a new report filename.'}
$p=Start-Process -FilePath (Join-Path $root 'AeroNest.exe') -ArgumentList ('--self-check "'+$Report+'"') -WorkingDirectory $root -WindowStyle Hidden -Wait -PassThru
if(!(Test-Path -LiteralPath $Report)){throw 'Preflight did not start. Check Windows system ICU and runtime files.'}
$j=Get-Content -LiteralPath $Report -Raw -Encoding UTF8|ConvertFrom-Json
$j|ConvertTo-Json -Depth 8
"REPORT=$Report"
if($p.ExitCode -ne 0 -or !$j.supportedEnvironment -or $j.desktopBackendConnected -or $j.desktopModified){exit 3}
'AERONEST_PREFLIGHT=PASS DESKTOP_BACKEND=NOT_CONNECTED DESKTOP_WRITES=0'
