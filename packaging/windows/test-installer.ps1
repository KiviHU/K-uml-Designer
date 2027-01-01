# Installs, checks and removes the program for real. Only for machines that are
# thrown away afterwards, such as those of GitHub.
param([Parameter(Mandatory)][string]$Setup)
$ErrorActionPreference = 'Stop'

function Invoke-Quietly([string]$File, [string[]]$Arguments) {
    $process = Start-Process $File -ArgumentList (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART') + $Arguments) -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "$File ended with $($process.ExitCode)" }
}
function Assert-True($Condition, [string]$What) {
    if (-not $Condition) { throw "Failed: $What" }
    "ok: $What"
}
$command = 'HKLM:\Software\Classes\KumlDesigner.Project\shell\open\command'

$default = "${env:ProgramFiles(x86)}\K-uml-Designer"
$chosen = "$env:RUNNER_TEMP\another folder\K-uml"
foreach ($case in @(@{ Folder = $default; Arguments = @() },
                    @{ Folder = $chosen; Arguments = @("/DIR=`"$chosen`"") })) {
    $folder = $case.Folder
    Invoke-Quietly $Setup $case.Arguments
    Assert-True (Test-Path "$folder\k-uml-designer.exe") "installed into $folder"
    Assert-True (Test-Path "$folder\assets\lang\hu\app.json") 'the assets are there'
    Assert-True ((Get-Item $command).GetValue('') -eq "`"$folder\k-uml-designer.exe`" `"%1`"") '.kuml opens with it'
    Assert-True (Test-Path "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\K-uml Designer.lnk") 'it is in the Start menu'
    Invoke-Quietly $Setup $case.Arguments # again, as an update
    Assert-True (Test-Path "$folder\k-uml-designer.exe") 'updated'

    Set-Content "$folder\mine.txt" 'mine'
    Invoke-Quietly "$folder\unins000.exe" @()
    for ($i = 0; $i -lt 30 -and (Test-Path "$folder\unins000.exe"); $i++) { Start-Sleep 1 }
    $left = @(Get-ChildItem $folder -Recurse -File | ForEach-Object Name)
    Assert-True (($left -join ',') -eq 'mine.txt') 'removed, except for the file of the user'
    Assert-True (-not (Test-Path $command)) 'the file type is gone'
    Remove-Item $folder -Recurse
}
