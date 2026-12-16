param([switch]$SkipRestart)

$ErrorActionPreference = 'Stop'

function Invoke-Compose {
    docker compose --file (Join-Path $PSScriptRoot 'docker-compose.yml') @args
    if ($LASTEXITCODE -ne 0) {
        throw "docker compose $args exited with code $LASTEXITCODE"
    }
}

Invoke-Compose up --detach --build --wait --wait-timeout 90 broker device
Invoke-Compose run --rm --no-deps test

if (-not $SkipRestart) {
    $deviceBefore = Invoke-Compose ps --quiet device
    $startedBefore = docker inspect --format '{{.State.StartedAt}}' $deviceBefore
    if ($LASTEXITCODE -ne 0) { throw 'Could not inspect the simulator before broker restart' }

    Invoke-Compose restart broker
    Invoke-Compose up --detach --wait --wait-timeout 90 --no-deps broker
    Invoke-Compose run --rm --no-deps test

    $deviceAfter = Invoke-Compose ps --quiet device
    $startedAfter = docker inspect --format '{{.State.StartedAt}}' $deviceAfter
    if ($LASTEXITCODE -ne 0 -or $deviceBefore -ne $deviceAfter -or $startedBefore -ne $startedAfter) {
        throw 'The simulator did not stay running during the broker restart'
    }
    Write-Output 'PASS broker restart: same device process resumed telemetry and command replies'
}
