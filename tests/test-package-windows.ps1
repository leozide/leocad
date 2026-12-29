# Run elevated on a disposable Windows desktop without an existing LeoCAD install.
param([Parameter(Mandatory)][string]$Installer)

$ErrorActionPreference = 'Stop'
$Installer = (Resolve-Path $Installer).Path
$Work = Join-Path $env:TEMP ("LeoCAD Test " + [guid]::NewGuid())
$Root = Join-Path $Work 'Installed App'
$App = Join-Path $Root 'leocad.exe'
$Script = Join-Path $PSScriptRoot 'python_package.py'
$Examples = Join-Path $PSScriptRoot '..\docs\python'
$Registry = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', 'Registry32')
$Key = "Software\LeoCAD Software\LeoCAD\PythonFiles\$Root"

function Invoke-Installer([string]$File, [string]$Arguments) {
    $process = Start-Process $File -ArgumentList $Arguments -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Installer failed ($($process.ExitCode))" }
}

function Test-LeoCAD([string]$Mode) {
    $report = Join-Path $Work "$Mode.json"
    $process = Start-Process $App -ArgumentList "-script `"$Script`" -- `"$report`"" `
        -WorkingDirectory $Work -PassThru
    if (-not $process.WaitForExit(90000)) {
        $process.Kill()
        throw "Timed out in $Mode"
    }
    if ($Mode -eq 'MissingZip') {
        if ($process.ExitCode -ne 1 -or (Test-Path $report)) { throw 'Expected startup failure' }
        return
    }
    $json = Get-Content $report -Raw
    Write-Host $json
    $result = $json | ConvertFrom-Json
    if ($process.ExitCode -ne 0 -or $result.python_smoke -ne ($Mode -ne 'MissingSSL')) {
        throw "Unexpected result in $Mode"
    }
    if ($Mode -eq 'MissingSSL' -and $result.error -notmatch '_ssl') { throw 'Expected missing _ssl' }
}

if ($Registry.OpenSubKey('Software\Microsoft\Windows\CurrentVersion\Uninstall\LeoCAD')) {
    throw 'Use a clean VM'
}
New-Item $Work -ItemType Directory | Out-Null
Invoke-Installer $Installer "/S /D=$Root"
$inventory = $Registry.OpenSubKey($Key, $true)
$files = $inventory.GetValueNames()
if ($files -notcontains 'python313.dll' -or $files -notcontains 'examples\python\leocad.pyi') {
    throw 'Incomplete Python inventory'
}
# Simulate an obsolete module from a previous version and a user-created example.
$inventory.SetValue('obsolete.pyd', '')
$inventory.Close()
Set-Content "$Root\obsolete.pyd" 'obsolete'
Set-Content "$Root\examples\python\mine.py" 'user'
Invoke-Installer $Installer "/S /D=$Root"
if (Test-Path "$Root\obsolete.pyd") { throw 'Upgrade left stale files' }
if (Test-Path "$Root\.leocad-python-stage.json") { throw 'Installed build metadata' }
foreach ($file in $files) {
    if (-not (Test-Path "$Root\$file" -PathType Leaf)) { throw "Missing $file" }
}
foreach ($file in Get-ChildItem "$Examples\*" -Include *.py,leocad.pyi) {
    $copy = "$Root\examples\python\$($file.Name)"
    if ((Get-FileHash $copy).Hash -ne (Get-FileHash $file.FullName).Hash) {
        throw "Incorrect installed file $copy"
    }
}

Set-Content "$Work\codeop.py" 'raise RuntimeError("used PYTHONPATH")'
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
Remove-Item Env:PYTHONHOME,Env:PYTHONPATH,Env:PYTHONUSERBASE,Env:QT_PLUGIN_PATH -ErrorAction SilentlyContinue
Test-LeoCAD Clean
$env:PYTHONPATH = $env:PYTHONHOME = $env:PYTHONUSERBASE = $Work
Test-LeoCAD Conflicting
Move-Item "$Root\python313.zip" $Work
Test-LeoCAD MissingZip
Move-Item "$Work\python313.zip" $Root
Move-Item "$Root\_ssl.pyd" $Work
Test-LeoCAD MissingSSL
Move-Item "$Work\_ssl.pyd" $Root

Invoke-Installer "$Root\Uninstall.exe" "/S _?=$Root"
foreach ($file in $files) {
    if (Test-Path "$Root\$file") { throw "Uninstall left $file" }
}
if ($Registry.OpenSubKey($Key) -or (Get-Content "$Root\examples\python\mine.py") -ne 'user') {
    throw 'Uninstall left the inventory or modified user files'
}
