$ErrorActionPreference = 'Stop'
$model = if ($env:NOQERI_BOOTSTRAP_MODEL) { $env:NOQERI_BOOTSTRAP_MODEL } else { 'native' }
if ($model -eq 'nqri') {
  $script = Join-Path $PSScriptRoot 'bootstrap-nqri.ps1'
  & $script
} else {
  $script = Join-Path $PSScriptRoot 'bootstrap-native.ps1'
  & $script
}
exit $LASTEXITCODE
