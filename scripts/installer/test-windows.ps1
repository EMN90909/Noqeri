param(
  [Parameter(Mandatory=$true)][string]$Stage,
  [Parameter(Mandatory=$true)][string]$Setup,
  [switch]$ExecuteCompiler
)
$ErrorActionPreference = 'Stop'
$stagePath = (Resolve-Path $Stage).Path
$setupPath = (Resolve-Path $Setup).Path
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ('Noqeri installer smoke ' + [Guid]::NewGuid().ToString('N'))
$reg = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Noethric.NoqeriSDK'
if (Test-Path $reg) { throw 'Test requires a clean Windows user with no registered SDK' }
try {
  New-Item -ItemType Directory -Path $testRoot | Out-Null
  Set-Content -LiteralPath "$testRoot/keep-user-data.txt" -Value 'must survive refusal'
  $p = Start-Process -FilePath $setupPath -ArgumentList "/S /D=$testRoot" -Wait -PassThru
  if ($p.ExitCode -eq 0 -or (Test-Path "$testRoot/bin/noqeri.exe") -or !(Test-Path "$testRoot/keep-user-data.txt") -or (Test-Path $reg)) { throw 'Installer must reject a nonempty directory without altering its contents' }
  Remove-Item -LiteralPath "$testRoot/keep-user-data.txt"
  $p = Start-Process -FilePath $setupPath -ArgumentList "/S /D=$testRoot" -Wait -PassThru
  if ($p.ExitCode -ne 0) { throw "Setup exit code $($p.ExitCode)" }
  foreach ($source in Get-ChildItem -LiteralPath $stagePath -Recurse -File) {
    $rel = [IO.Path]::GetRelativePath($stagePath,$source.FullName)
    $dest = Join-Path $testRoot $rel
    if (!(Test-Path -LiteralPath $dest -PathType Leaf)) { throw "Missing installed file $rel" }
    if ((Get-FileHash $source.FullName).Hash -ne (Get-FileHash $dest).Hash) { throw "Installed bytes differ: $rel" }
  }
  $info = Get-ItemProperty $reg
  if ($info.Publisher -ne 'Noethric' -or $info.InstallLocation -ne $testRoot) { throw 'Uninstall publisher/location mismatch' }
  if ($ExecuteCompiler) {
    & "$testRoot/bin/noqeri.exe" --version
    if ($LASTEXITCODE -ne 0) { throw 'Installed compiler failed' }
  }
  Set-Content -LiteralPath "$testRoot/keep-user-data.txt" -Value 'must survive uninstall'
  $p = Start-Process -FilePath "$testRoot/Uninstall.exe" -ArgumentList '/S' -Wait -PassThru
  if ($p.ExitCode -ne 0 -or !(Test-Path "$testRoot/keep-user-data.txt") -or (Test-Path "$testRoot/bin/noqeri.exe") -or (Test-Path $reg)) { throw 'Uninstall qualification failed' }
  Write-Host 'PASS: Noethric installer rejected nonempty destination, installed exact payload, registered and preserved unrelated data.'
} finally {
  if (Test-Path $reg) { Remove-Item -LiteralPath $reg -Force }
  if (Test-Path $testRoot) { Remove-Item -LiteralPath $testRoot -Recurse -Force }
  $menu = Join-Path ([Environment]::GetFolderPath('Programs')) 'Noethric\Noqeri SDK Terminal.lnk'
  if (Test-Path $menu) { Remove-Item -LiteralPath $menu -Force }
}
