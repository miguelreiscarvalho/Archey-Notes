param(
    [string]$LabRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$Version = '1.3.8',
    [string]$Document,
    [switch]$Stock
)
$ErrorActionPreference = 'Stop'
$appRoot = Join-Path $LabRoot "app\$Version\xournalpp-$Version-windows-portable-AMD64"
$executable = Join-Path $appRoot 'bin\xournalpp.exe'
$runtimeFile = Join-Path $LabRoot 'profile\editor-runtime.json'
if (!$Stock -and (Test-Path -LiteralPath $runtimeFile)) {
    $runtime = Get-Content -LiteralPath $runtimeFile -Raw | ConvertFrom-Json
    if ($runtime.version -ne 1 -or !$runtime.executable) { throw 'Configuracao do editor invalida.' }
    $selectedExecutable = if ($null -ne $runtime.stableExecutable) { $runtime.stableExecutable } else { $runtime.executable }
    if ($selectedExecutable -isnot [string] -or !$selectedExecutable) { throw 'Caminho fixo do editor invalido.' }
    $resolvedBinary = [IO.Path]::GetFullPath((Join-Path $LabRoot $selectedExecutable))
    $allowedRoot = [IO.Path]::GetFullPath($LabRoot).TrimEnd('\') + '\'
    if (!$resolvedBinary.StartsWith($allowedRoot,[StringComparison]::OrdinalIgnoreCase) -or [IO.Path]::GetFileName($resolvedBinary) -ne 'xournalpp.exe') { throw 'O executavel deve pertencer ao laboratorio.' }
    $executable = $resolvedBinary
}
if (!(Test-Path -LiteralPath $executable)) { throw "Executavel ausente: $executable" }
$startInfo = New-Object System.Diagnostics.ProcessStartInfo
$startInfo.FileName = $executable
$startInfo.UseShellExecute = $false
$startInfo.WorkingDirectory = Join-Path $LabRoot 'documents'
$storageFile = Join-Path $LabRoot 'profile\study-storage.json'
if (Test-Path -LiteralPath $storageFile) {
    $storage = Get-Content -LiteralPath $storageFile -Raw | ConvertFrom-Json
    $semester = @($storage.semesters | Where-Object { $_.id -eq $storage.activeSemesterId })
    if ($storage.version -ne 1 -or $semester.Count -ne 1 -or ![IO.Path]::IsPathRooted($semester[0].directory) -or !(Test-Path -LiteralPath $semester[0].directory -PathType Container)) { throw 'A pasta do semestre não está disponível.' }
    $startInfo.WorkingDirectory = $semester[0].directory
}
foreach ($entry in @{
    XDG_CONFIG_HOME = 'profile\config'
    XDG_CACHE_HOME = 'profile\cache'
    XDG_DATA_HOME = 'profile\data'
    XDG_STATE_HOME = 'profile\state'
    TEMP = 'profile\temp'
    TMP = 'profile\temp'
}.GetEnumerator()) {
    $directory = Join-Path $LabRoot $entry.Value
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $startInfo.EnvironmentVariables[$entry.Key] = $directory
}
New-Item -ItemType Directory -Force -Path $startInfo.WorkingDirectory | Out-Null
if ($Document) {
    $resolvedDocument = (Resolve-Path -LiteralPath $Document).Path
    $startInfo.Arguments = '"' + $resolvedDocument + '"'
}
$startInfo.EnvironmentVariables['PATH'] = (Join-Path $LabRoot 'tools\TinyTeX\bin\windows') + ';' + $env:PATH
$startInfo.EnvironmentVariables['XOURNAL_LAB_ROOT'] = $LabRoot
$startInfo.EnvironmentVariables['XOURNAL_TRACOS_WORKER'] = Join-Path $LabRoot 'tools\tracos-engine\TracosRecognitionHost.exe'
$process = [System.Diagnostics.Process]::Start($startInfo)
Write-Output "Xournal++ Lab $Version iniciado (PID $($process.Id))."
