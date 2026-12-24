# 自解压包

先按[构建说明](../../docs/BUILD.md)生成 Windows x64 运行目录。用还没启动过的目录打包，里面应当有 `manifest.json`，没有 `data/`。

在仓库根目录用 PowerShell 7 执行：

```powershell
$package = '.\dist\AeroNest-1.0.1-win11-x64'
.\scripts\portable\Build.ps1 -PackageDirectory $package -BuildDirectory '.\build\portable'
```

脚本调用 Windows 的 .NET Framework 4.x 编译器。输出目录必须是新路径。分发时只需要其中的 `AeroNest-1.0.1-Win11-x64.exe`。构建过程中会重新计算文件清单、压缩包校验值和解压总大小，不会修改源码。

双击 EXE 可以选择保存位置。只想解压时也可在命令行运行：

```powershell
$exe = '.\build\portable\AeroNest-1.0.1-Win11-x64.exe'
$target = Join-Path $PWD 'build\unpacked'
$process = Start-Process -FilePath $exe -ArgumentList ('--extract-only "' + $target + '"') -Wait -PassThru
$process.ExitCode
```

返回 `0` 表示已校验并解压，`8` 表示目标已存在。该命令不会启动桌面卡片。
