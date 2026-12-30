param([Parameter(Mandatory)][string]$Checker)
$ErrorActionPreference='Stop'
# Match the record that the runtime controller obtains from a real Windows
# process without starting a game or sending input.
$process=Get-Process -Id $PID
$started=$process.StartTime.ToUniversalTime().ToString('o')
& $Checker $PID $process.Path $started
if ($LASTEXITCODE) {throw 'The launcher rejected the actual controller-format process identity.'}
& $Checker $PID $process.Path '2000-01-01T00:00:00.0000000Z'
if (!$LASTEXITCODE) {throw 'The launcher accepted a stale process creation time.'}
exit 0
