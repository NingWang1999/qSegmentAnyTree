[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateSet('Install','Review','Check','Start','TestHost')]
    [string]$Action
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$kit = Split-Path -Parent $PSScriptRoot
$base = Join-Path $env:LOCALAPPDATA 'qSegmentAnyTree'
$stable = Join-Path $base 'hosts\2.14.0\CloudCompare_v2.14.0.bin_x64'
$archive = Join-Path $base 'downloads-v1\cc214.7z'
$archiveHash = '6EF51F9FFD011B0BFEFC8DF9D8BD2AC0BB8B5889D843D8BA5821F62857F674FC'
$hashes = @{
    stable = @{
        'CloudCompare.exe' = '787E09D33165FADFA76DD60FC4BC8A4746B294D882885184B82FA01F9534FA9A'
        'CCPluginAPI.dll' = 'E4DA5945DD80664F0B3E383A0B26513F9878B5887F25095DFA664EF46585DB5E'
        'QCC_DB_LIB.dll' = '9CB68217C67C36E5908A88233347A633BD8DD075656C472CB67957A4B28983B2'
        'CCCoreLib.dll' = '12C7FABC6477684B498997F058F31CBCCFCBA24433AE3A24CC14C3E4F84AF0E3'
        'Qt6Core.dll' = '0CC62E841959FB8F6D366EA116C6F6BBC273E30F0EF90D8AA2E4ADEB81FD63F8'
    }
    alpha = @{
        'CloudCompare.exe' = '74617E029A9ECCC9E41436C0E853CBC4F2FA49EAC457AAFE2D454EA46777BB1C'
        'CCPluginAPI.dll' = '687DF09F4BEE31A507E8FD975D07C70C4AFA340ED817DA9476234660CA862A91'
        'QCC_DB_LIB.dll' = 'C5F090B2BEDB8A2231D06E82C05A5D335F2EFBA030176B05C42460437396E18A'
        'CCCoreLib.dll' = '3885962B7D2B63B071B0440E6185EDFCB6293E60F3DE62C84B50F789C2244718'
        'Qt5Core.dll' = '8D2FF4CE9096DDCCC4F4CD62C2E41FC854CFD1B0D6E8D296645A7F5FD4AE565A'
    }
}

function Confirm-PackageHash([string]$File, [string]$Hash) {
    if (!(Test-Path -LiteralPath $File -PathType Leaf)) {throw "Missing file: $File"}
    if ((Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash -ne $Hash) {
        throw "SHA256 mismatch: $File. Check your release archive or CloudCompare version."
    }
}

function Get-PortableHost {
    if (Test-Path -LiteralPath (Join-Path $stable 'CloudCompare.exe')) {return}
    $directory = Split-Path -Parent $stable
    if (Test-Path -LiteralPath $stable) {
        throw "Incomplete portable installation at $stable. Preserve it and use QSAT_CC with a verified host."
    }
    New-Item -ItemType Directory -Path $directory,(Split-Path -Parent $archive) -Force | Out-Null
    if (!(Test-Path -LiteralPath $archive)) {
        Write-Host "Downloading the official CloudCompare 2.14.0 x64 archive (101 MB) ..."
        $url = "https://www.cloudcompare.org/release/CloudCompare_v2.14.0_bin_x64.7z"
        $partial = "$archive.$([guid]::NewGuid().ToString('N')).partial"
        & "$env:SystemRoot\System32\curl.exe" --fail --location --retry 3 --proto '=https' --connect-timeout 30 -o $partial $url
        if ($LASTEXITCODE) {throw "Download failed. See README.md for manual installation."}
        Confirm-PackageHash $partial $archiveHash
        [IO.File]::Move($partial,$archive)
    }
    Confirm-PackageHash $archive $archiveHash
    Write-Host "Unpacking portable CloudCompare in $directory"
    & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $directory
    if ($LASTEXITCODE) {throw "Archive extraction failed. See README.md."}
}

function Test-PluginHost {
    $probe = Join-Path $base ('checks\' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $probe -Force | Out-Null
    0..49 | ForEach-Object {"0.1 1.0 $_"} | Set-Content (Join-Path $probe 'probe.xyz') -Encoding ascii
    $arguments = @('-SILENT','-LOG_FILE','check.log','-AUTO_SAVE','OFF','-O','probe.xyz','-SF_ADD_CONST','PredInstance','3','-SATV2_SPLIT')
    $p = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $probe -WindowStyle Hidden -PassThru
    if (!$p.WaitForExit(90000)) {throw "CloudCompare did not finish within 90 s. Inspect $probe"}
    if ($p.ExitCode -ne 0 -or !(Select-String -LiteralPath (Join-Path $probe 'check.log') -Pattern 'SATv2 Tree 3: 50 points' -SimpleMatch -Quiet)) {
        throw "Plugin load or split failed. Inspect $probe\check.log"
    }
    Write-Host "PASS: CloudCompare $target and native split."
}

function Invoke-LinuxSetup([bool]$OnlyCheck) {
    if (!(Get-Command wsl.exe -ErrorAction SilentlyContinue)) {throw 'Install WSL2 Ubuntu first. See README.md.'}
    $arguments = @('-d',$env:QSAT_DISTRO,'--cd',$PSScriptRoot,'--exec','python3','-B','setup.py')
    if ($OnlyCheck) {$arguments += '--check'}
    & wsl.exe @arguments
    if ($LASTEXITCODE) {throw "WSL setup or GPU check failed. Check wsl -l -v and the diagnostics above."}
}

try {
    if (![Environment]::Is64BitOperatingSystem) {throw 'Windows x64 required.'}
    if (!(Test-Path -LiteralPath "$kit\SHA256SUMS.txt")) {throw 'Please use the Windows release ZIP, not the source archive.'}
    foreach ($line in (Get-Content -LiteralPath "$kit\SHA256SUMS.txt")) {
        if ($line -notmatch '^([0-9a-f]{64})  ([a-z0-9._/-]+)$') {throw 'Invalid release manifest'}
        Confirm-PackageHash (Join-Path $kit $Matches[2]) $Matches[1]
    }
    if (!$env:QSAT_DISTRO) {$env:QSAT_DISTRO='Ubuntu'}
    if ($env:QSAT_CC) {
        $directory = (Resolve-Path -LiteralPath $env:QSAT_CC).Path
    } else {
        if ($Action -in 'Install','Review','TestHost') {Get-PortableHost}
        $directory = $stable
    }
    $exe = Join-Path $directory 'CloudCompare.exe'
    if (!(Test-Path -LiteralPath $exe -PathType Leaf)) {throw 'Run Install.cmd or Review.cmd first.'}
    $target = if (Test-Path -LiteralPath "$directory\Qt6Core.dll") {'stable'} else {'alpha'}
    foreach ($file in $hashes[$target].Keys) {
        Confirm-PackageHash (Join-Path $directory $file) $hashes[$target][$file]
    }
    # Scope the DLL and runtime paths to this process, without touching global app settings.
    $env:CC_PLUGIN_PATH = Join-Path $kit "bin\$target"
    $env:PATH = "$directory;$env:SystemRoot\System32;$env:SystemRoot"
    $env:QT_PLUGIN_PATH = $directory
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $directory 'platforms'
    if ($Action -ne 'Start') {Test-PluginHost}
    if ($Action -in 'Install','Check') {Invoke-LinuxSetup ($Action -eq 'Check')}
    if ($Action -in 'Start','Review') {
        Start-Process -FilePath $exe -WorkingDirectory $directory
    } elseif ($Action -eq 'Install') {
        Write-Host 'Installation complete. Open Start.cmd from this folder for each session.'
    }
} catch {
    Write-Host "ERROR: $_" -ForegroundColor Red
    exit 1
}
