<#
.SYNOPSIS
  Format check for every C/C++ source file of the repository.

.DESCRIPTION
  Runs clang-format --dry-run over every tracked C/C++ source file (and any a git add
  has not seen yet) against .clang-format. Submodules (the SDKs) and generated files
  are not ours and are skipped.
  Prints one "file:line: format" line per finding. It exits 1 when there are any once $enforced is on;
  while it is off the check only reports and exits 0.
  Exits 0 with a one-line summary when clean.

  clang-format is taken from -ClangFormat, then from PATH. When it is not installed
  (a fresh clone, CI) the check prints "skipped" and exits 0.

.PARAMETER ClangFormat
  Path to clang-format.exe. Default: the one on PATH.

.EXAMPLE
  tools\format-check.ps1
#>
param(
    [string]$ClangFormat
)
$ErrorActionPreference = 'Continue'
# $enforced = $true exits 1 on a finding; $false prints the findings and exits 0.
$enforced = $true
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

$tool = $null
if ($ClangFormat) {
    if (-not (Test-Path -LiteralPath $ClangFormat -PathType Leaf)) { Write-Host ("format-check: clang-format not found at '{0}'" -f $ClangFormat); exit 1 }
    $tool = $ClangFormat
}
else { $tool = (Get-Command clang-format -ErrorAction SilentlyContinue).Source }
if (-not $tool) { Write-Host 'format-check: skipped, clang-format not found'; exit 0 }

$source = '\.(c|cc|cpp|h|hpp|inl)$'
$notOurs = '^(StarRupture SDK|plugin-sdk)/|\.generated\.|^modules/common/json(_fwd)?\.hpp$'
$tracked = @(git -c core.quotepath=off ls-files)
$fresh = @(git -c core.quotepath=off ls-files --others --exclude-standard)
$files = @($tracked + $fresh | Where-Object { $_ -match $source -and $_ -notmatch $notOurs -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Sort-Object -Unique)

$findings = @()
foreach ($f in $files) {
    try {
        $out = @(& $tool --dry-run --Werror --style=file $f 2>&1 | ForEach-Object { "$_" })
    }
    catch {
        Write-Host ("format-check: cannot run clang-format: {0}" -f $_.Exception.Message)
        exit 1
    }
    $code = $LASTEXITCODE
    $seen = @{}
    foreach ($o in $out) {
        if ($o -match '^(.+?):(\d+):\d+: (error|warning)') {
            $key = $Matches[2]
            if (-not $seen.ContainsKey($key)) { $seen[$key] = $true; $findings += ('{0}:{1}: format' -f $f, $key) }
        }
    }
    # A failed run that printed no finding line checked nothing: count it, never call it clean.
    if ($code -ne 0 -and $seen.Count -eq 0) {
        $first = ($out | Where-Object { $_ -and $_.Trim() } | Select-Object -First 1)
        $findings += ('{0}: clang-format failed (exit {1}): {2}' -f $f, $code, $first)
    }
}

if ($findings.Count -gt 0) {
    $findings | ForEach-Object { Write-Host $_ }
    Write-Host ("format-check: {0} finding(s) in {1} file(s){2}" -f $findings.Count, $files.Count, $(if ($enforced) { '' } else { ' (report only)' }))
    if ($enforced) { exit 1 }
    exit 0
}
Write-Host ("format-check: clean, {0} file(s)" -f $files.Count)
exit 0
