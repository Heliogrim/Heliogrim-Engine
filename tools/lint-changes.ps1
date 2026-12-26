<#
.SYNOPSIS
Reports the style violations which the working tree adds to its base branch.

.DESCRIPTION
Checks every source file which differs from the merge base with -Base, untracked files too. The baseline is generated
from the old versions of these files, so it is never stored and never stale. A known violation counts as new once its
line is edited. Exit code: 0 clean, 1 findings, 2 the check did not run.

.EXAMPLE
pwsh tools/lint-changes.ps1
#>
param(
	[string] $Base = 'origin/master',
	[string] $Repo = (Split-Path $PSScriptRoot),
	[string] $Linter = ''
)

$ErrorActionPreference = 'Stop'
# an error of PowerShell itself would exit with 1, like findings
trap { [Console]::Error.WriteLine("lint-changes: $_"); exit 2 }
$PSNativeCommandUseErrorActionPreference = $false
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$OutputEncoding = [Text.UTF8Encoding]::new($false)

function Stop-Check([string] $Message) {
	[Console]::Error.WriteLine("lint-changes: $Message")
	exit 2
}

function Invoke-Git {
	$out = & git -C $Repo -c core.quotepath=off @args
	if ($LASTEXITCODE) { Stop-Check "git $($args[0]) failed" }
	$out
}

$Repo = (Resolve-Path $Repo).Path
if (-not $Linter) { $Linter = Join-Path $Repo 'dist/Debug/amd64-windows-clang/Heliogrim-Tool.Linter.exe' }
if (-not (Test-Path $Linter -PathType Leaf)) { Stop-Check "no linter at '$Linter', build the target Heliogrim-Tool.Linter" }
$Linter = (Resolve-Path $Linter).Path

$from = Invoke-Git merge-base $Base HEAD
$sources = '\.(cpp|h|hpp|inl|ixx|ccm)$'

# new name -> old name, empty for a new file
$files = [ordered]@{}
foreach ($line in Invoke-Git diff --name-status -M --diff-filter=d $from '--' src) {
	$status, $first, $second = $line -split "`t"
	if ($status -match '^[RC]') { $files[$second] = $first }
	else { $files[$first] = $status -eq 'A' ? '' : $first }
}
foreach ($name in Invoke-Git ls-files --others --exclude-standard '--' src) { $files[$name] = '' }

$checked = @($files.Keys | Where-Object { $_ -match $sources })
if (-not $checked) { 'no changed source files'; exit 0 }

$temp = Join-Path (Invoke-Git rev-parse --absolute-git-dir) "lint-changes-$PID"
try {
	$old = New-Item -ItemType Directory (Join-Path $temp 'old')
	$new = New-Item -ItemType Directory (Join-Path $temp 'new')
	$baseline = Join-Path $temp 'baseline.txt'
	New-Item -ItemType File $baseline | Out-Null

	# the old versions under their new names, so a renamed file keeps its known violations
	$known = @($checked | Where-Object { $files[$_] })
	if ($known) {
		$env:GIT_INDEX_FILE = Join-Path $temp 'index'
		try {
			Invoke-Git read-tree $from
			# as arguments, a pipe would end every name with a carriage return; in groups, a command line is limited
			$names = @($known | ForEach-Object { $files[$_] } | Sort-Object -Unique)
			for ($at = 0; $at -lt $names.Count; $at += 100) {
				$group = $names[$at..($at + 99)]
				Invoke-Git checkout-index "--prefix=$($old.FullName -replace '\\', '/')/" $group
			}
		} finally { Remove-Item Env:GIT_INDEX_FILE }

		foreach ($name in $known) {
			$target = Join-Path $new $name
			New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
			Copy-Item -LiteralPath (Join-Path $old $files[$name]) $target
		}

		Push-Location $new
		try { $written = & $Linter check src "--baseline=$baseline" --write-baseline 2>&1 } finally { Pop-Location }
		if ($LASTEXITCODE) { $written; Stop-Check 'the old versions cannot be checked' }
	}

	Push-Location $Repo
	try {
		$checked | & $Linter check --files-from=- "--baseline=$baseline" | Where-Object { $_ -notmatch '^the baseline can be tightened' }
		$code = $LASTEXITCODE
	} finally { Pop-Location }
} finally {
	if (Test-Path $temp) { Remove-Item -Recurse -Force $temp }
}

"$($checked.Count) changed source files since $($from.Substring(0, 9))"
exit $code
