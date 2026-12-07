param(
  [Parameter(Mandatory=$true)][string]$Stage,
  [Parameter(Mandatory=$true)][string]$Output,
  [Parameter(Mandatory=$true)][string]$Version,
  [Parameter(Mandatory=$true)][ValidateSet('windows-x86','windows-x86_64','windows-aarch64')][string]$Target
)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw 'Expected four-component compiler version' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$stagePath = (Resolve-Path $Stage).Path
$outputPath = [IO.Path]::GetFullPath($Output)
$art = (Resolve-Path (Join-Path $root 'Brand/publisher')).Path
$tool = Get-Command makensis.exe -ErrorAction SilentlyContinue
if (!$tool) {
  $paths = @("$env:ProgramFiles\NSIS\makensis.exe", "${env:ProgramFiles(x86)}\NSIS\makensis.exe")
  $exe = $paths | Where-Object { Test-Path $_ } | Select-Object -First 1
  if (!$exe) { throw 'NSIS 3.x is required to build the custom wizard' }
} else { $exe = $tool.Source }
foreach ($file in @('bin/noqeri.exe','bin/noqeri-nqri.exe','bin/noqeri-web.exe','bin/noqeri-pkg.exe','share/noqeri/publisher.json','share/noqeri/noqeri-shell.cmd')) {
  if (!(Test-Path (Join-Path $stagePath $file) -PathType Leaf)) { throw "Missing SDK file: $file" }
}
$work = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $work | Out-Null
try {
  $cleanup = Join-Path $work 'cleanup.nsh'
  $lines = [Collections.Generic.List[string]]::new()
  $dirs = [Collections.Generic.List[string]]::new()
  $members = Get-ChildItem -LiteralPath $stagePath -Force -Recurse
  foreach ($item in $members) {
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Unsafe SDK reparse point: $item" }
    $rel = [IO.Path]::GetRelativePath($stagePath,$item.FullName)
    if ($rel -match '["$\r\n]' -or $rel -match '^\.\.') { throw "Unsafe SDK filename: $rel" }
    if ($item.PSIsContainer) { $dirs.Add($rel) }
    else { $lines.Add(('Delete "$INSTDIR\{0}"' -f $rel)) }
  }
  foreach ($dir in ($dirs | Sort-Object { $_.Length } -Descending)) { $lines.Add(('RMDir "$INSTDIR\{0}"' -f $dir)) }
  [IO.File]::WriteAllLines($cleanup,$lines,[Text.UTF8Encoding]::new($false))
  New-Item -ItemType Directory -Path (Split-Path -Parent $outputPath) -Force | Out-Null
  & $exe "/V3" "/DSDK_VERSION=$Version" "/DSDK_TARGET=$Target" "/DSDK_STAGE=$stagePath" "/DSDK_OUTPUT=$outputPath" "/DSDK_ART=$art" "/DSDK_CLEANUP=$cleanup" (Join-Path $PSScriptRoot 'noqeri.nsi')
  if ($LASTEXITCODE -ne 0 -or !(Test-Path $outputPath)) { throw 'Custom Noqeri setup compilation failed' }
  $info = (Get-Item $outputPath).VersionInfo
  if ($info.CompanyName -ne 'Noethric' -or $info.ProductName -ne 'Noqeri SDK') { throw 'Setup version metadata mismatch' }
} finally {
  Remove-Item -LiteralPath $work -Recurse -Force
}
