# Build with the headers and DLL exports of the matching CloudCompare host.
[CmdletBinding()]
param(
    [ValidateSet('stable','alpha')][string]$Target = 'stable',
    [Parameter(Mandatory)][string]$CloudCompare,
    [Parameter(Mandatory)][string]$Qt,
    [Parameter(Mandatory)][string]$Sdk,
    [string]$VisualStudio,
    [string]$OutRoot = "$PSScriptRoot\..\build",
    [switch]$TestNative
)
$ErrorActionPreference = 'Stop'
$src = (Resolve-Path "$PSScriptRoot\..").Path
$cc = Join-Path $Sdk 'CloudCompare-2.14.0'
$core = Join-Path $Sdk 'CCCoreLib-38bd1542efa51db7e1afd93c61102a86210e2f1c'
$v = 'Qt6'
if ($Target -eq 'alpha') {
    $cc = Join-Path $Sdk 'CloudCompare-1871d4e6021a19f0f268fa67067d8251365feab8'
    $core = Join-Path $Sdk 'CCCoreLib-eb779a3c78145e090e9957b6c6f4001601900a2d'
    $v = 'Qt5'
}
if (!$VisualStudio) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudio = & $vswhere -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if (!$VisualStudio) {throw 'Visual Studio C++ tools not found'}
$cc = (Resolve-Path $cc).Path
$core = (Resolve-Path $core).Path
$CloudCompare = (Resolve-Path $CloudCompare).Path
$Qt = (Resolve-Path $Qt).Path
$incQt = Join-Path $Qt 'include'
if (Test-Path "$incQt\qt\QtCore") {$incQt = Join-Path $incQt qt}
$out = (New-Item -ItemType Directory -Force -Path (Join-Path $OutRoot $Target)).FullName
& "$VisualStudio\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Push-Location $out
try {
    $libs = @()
    foreach ($module in @(($v+'Core'), ($v+'Gui'), ($v+'Widgets'),'CCCoreLib','QCC_DB_LIB','QCC_GL_LIB','QCC_IO_LIB','CCPluginAPI')) {
        $libs += "$module.lib"
        if (Test-Path "$module.lib") { continue }
        $exports = & dumpbin.exe /nologo /exports "$CloudCompare\$module.dll" | ForEach-Object {
            if ($_ -match '^\s*\d+\s+[0-9a-f]+\s+[0-9a-f]+\s+(\S+)') { $Matches[1] }
        }
        if (!$exports) {throw "Cannot read $module exports"}
        @("LIBRARY $module.dll","EXPORTS") + $exports | Set-Content "$module.def" -Encoding ascii
        & lib.exe /nologo /machine:x64 "/def:$module.def" "/out:$module.lib"
        if ($LASTEXITCODE) {throw "Import library failed: $module"}
    }
    '#pragma once', '#define CC_CORE_LIB_API __declspec(dllimport)' | Set-Content CCCoreLibExport.h -Encoding ascii
    $inc = @('/I.',"/I$core\include","/I$incQt")
    foreach ($name in 'QtCore','QtGui','QtWidgets','QtOpenGL','QtOpenGLWidgets','QtOpenGLExtensions','QtConcurrent','QtNetwork','QtPrintSupport') {
        $inc += "/I$incQt\$name"
    }
    foreach ($lib in Get-ChildItem "$cc\libs" -Directory) { $inc += "/I$($lib.FullName)\include" }
    & "$Qt\bin\moc.exe" @($inc -replace '^/I','-I') "$src\Plugin.h" -o moc_Plugin.cpp
    if ($LASTEXITCODE) {throw 'moc failed'}
    & "$Qt\bin\rcc.exe" "$src\resources.qrc" -o resources.cpp
    if ($LASTEXITCODE) {throw 'rcc failed'}
    $inputFiles = @('/LD', "$src\Plugin.cpp")
    $binary = 'qSegmentAnyTreeReview.dll'
    if ($TestNative) {
        $inputFiles = @("$src\test_native.cpp")
        $binary = 'test_native.exe'
    }
    $language = @()
    if ($Target -eq 'stable') { $language = @('/Zc:__cplusplus', '/permissive-') }
    & cl.exe /nologo /utf-8 /std:c++17 /MD /EHsc /O2 /bigobj @language /DNDEBUG /DQT_NO_DEBUG /DNOMINMAX /D_USE_MATH_DEFINES /DUNICODE /D_UNICODE @inc @inputFiles moc_Plugin.cpp resources.cpp "$cc\libs\CCPluginStub\src\ccDefaultPluginInterface.cpp" /link "/OUT:$binary" /INCREMENTAL:NO @libs
    if ($LASTEXITCODE) {throw 'Build failed'}
    Get-FileHash -LiteralPath "$out\$binary"
} finally {Pop-Location}
