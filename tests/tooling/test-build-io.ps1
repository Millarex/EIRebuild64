#requires -Version 7.6.10
#requires -PSEdition Core
param([Parameter(Mandatory=$true)][string]$FixtureRoot)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../tools/build-io.ps1')
if([IO.Directory]::Exists($FixtureRoot)){throw 'Use a fresh fixture root.'}
$null=[IO.Directory]::CreateDirectory($FixtureRoot)
$source=Join-Path $FixtureRoot 'source';$dest=Join-Path $FixtureRoot 'dest'
$null=[IO.Directory]::CreateDirectory($source)
$script:checks=0
function Verify($Value,$Message){$script:checks++;if(!$Value){throw $Message}}
function Reject([scriptblock]$Action){$failed=$false;try{& $Action|Out-Null}catch{$failed=$true};Verify $failed 'Expected rejection.'}
[IO.File]::WriteAllText((Join-Path $source 'a.txt'),'one')
Copy-BuildTree $source $dest
$out=Join-Path $dest 'a.txt';$stamp=[IO.File]::GetLastWriteTimeUtc($out)
Copy-BuildTree $source $dest
Verify ([IO.File]::GetLastWriteTimeUtc($out) -eq $stamp) 'No-op restamped output.'
[IO.File]::WriteAllText((Join-Path $source 'a.txt'),'two')
[IO.File]::SetLastWriteTimeUtc((Join-Path $source 'a.txt'),$stamp.AddDays(-1))
Copy-BuildTree $source $dest
Verify ([IO.File]::ReadAllText($out) -ceq 'two') 'Same-size older change missed.'
Verify ([IO.File]::GetLastWriteTimeUtc($out) -gt $stamp) 'Changed source did not invalidate native output.'
Reject {Resolve-BuildChild $dest '../outside'}
$junction=Join-Path $FixtureRoot 'junction'
$null=New-Item -ItemType Junction -Path $junction -Target $source
try{Reject {Resolve-BuildChild $FixtureRoot 'junction/a.txt'}}finally{[IO.Directory]::Delete($junction)}
Write-Host "PASS: $script:checks build IO checks."
