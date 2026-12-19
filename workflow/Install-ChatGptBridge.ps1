param([string]$LabRoot=(Split-Path -Parent $PSScriptRoot),[string]$SourceExecutable=(Join-Path $env:USERPROFILE '.opencode\bin\opencode.exe'))
$ErrorActionPreference='Stop'
$SourceExecutable=(Resolve-Path -LiteralPath $SourceExecutable).Path
$version=(& $SourceExecutable --version | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $version -notmatch '^opencode v2\.2\.4$') {throw 'Use o executavel OpenCode 2.2.4, validado para esta integracao.'}
$target=Join-Path $LabRoot 'tools\opencode\opencode.exe'
if (Get-Process opencode -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $target}) {throw 'Feche o Archey Notes antes de atualizar seu servico de login.'}
New-Item -ItemType Directory -Path (Split-Path $target -Parent) -Force|Out-Null
if (Test-Path -LiteralPath $target) {
    if ((Get-FileHash $target).Hash -eq (Get-FileHash $SourceExecutable).Hash) {Write-Output 'OpenCode do Archey ja esta preparado.';return}
    $backup=Join-Path $LabRoot ('backups\opencode-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Path $backup|Out-Null
    Copy-Item -LiteralPath $target -Destination $backup
}
Copy-Item -LiteralPath $SourceExecutable -Destination $target -Force
if ((Get-FileHash $target).Hash -ne (Get-FileHash $SourceExecutable).Hash) {throw 'Conferencia do OpenCode falhou.'}
[IO.File]::WriteAllText((Join-Path (Split-Path $target -Parent) 'SOURCE.md'),"OpenCode 2.2.4, MIT: https://github.com/anomalyco/opencode`nCopia local do executavel; nenhuma credencial ou configuracao da Mesa foi copiada.`n",[Text.UTF8Encoding]::new($false))
Write-Output 'Servico de login do Archey preparado; autenticacao sera feita pelo usuario no aplicativo.'
