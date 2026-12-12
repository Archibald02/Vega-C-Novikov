$ErrorActionPreference = 'Stop'
$version = (Get-Content build/app-version.txt -Raw).Trim()
python .github/scripts/package_release.py --bundle dist --commit $env:GITHUB_SHA --version $version
if ($LASTEXITCODE -ne 0) { throw 'Windows ZIP packaging or verification failed' }

$archive = (Resolve-Path "release-output/QuantPriceLive-$version-Windows-x64.zip").Path
$pdf = Join-Path (Resolve-Path release-output).Path 'defense-export.pdf'
$root = Join-Path $env:RUNNER_TEMP ("qpl-defense-" + [guid]::NewGuid().ToString('N'))
Expand-Archive -LiteralPath $archive -DestinationPath $root
$manifest = Get-Content (Join-Path $root 'VERSION.json') -Raw | ConvertFrom-Json
if ($manifest.version -ne $version -or $manifest.commit -ne $env:GITHUB_SHA) {
    throw 'Unexpected version or commit in extracted ZIP'
}
Write-Output "Extracted $($manifest.version) at $($manifest.commit)"
$exe = Join-Path $root 'quant_price_live.exe'
$cli = Join-Path $root 'quant_holdout.exe'
$python = (Get-Command python -CommandType Application | Select-Object -First 1).Source
$example = Join-Path $root 'docs/examples/demo'
$stdout = Join-Path $root 'defense-stdout.log'
$stderr = Join-Path $root 'defense-stderr.log'
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$env:QT_QPA_PLATFORM = 'offscreen'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:QT_PLUGIN_PATH = $root
$env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $root 'platforms'
$rule = New-NetFirewallRule -DisplayName "QuantPriceLive offline test $PID" -Program $exe -Direction Outbound -Action Block -Profile Any
try {
    $launch = @{
        FilePath = $exe
        WorkingDirectory = $root
        ArgumentList = @('--defense-test', ('"' + $example + '"'), ('"' + $pdf + '"'))
        PassThru = $true
        RedirectStandardOutput = $stdout
        RedirectStandardError = $stderr
    }
    $process = Start-Process @launch
    if (-not $process.WaitForExit(60000)) {
        Stop-Process -Id $process.Id -Force
        throw 'Extracted application did not finish the offline check within 60 seconds'
    }
    Get-Content $stdout, $stderr -Encoding utf8
    if ($process.ExitCode -ne 0) { throw "Offline check failed with exit code $($process.ExitCode)" }
    $cliRule = New-NetFirewallRule -DisplayName "QuantPriceLive console offline test $PID" -Program $cli -Direction Outbound -Action Block -Profile Any
    try {
        & $python tests/check_holdout_cli.py demo $cli $example
        if ($LASTEXITCODE -ne 0) { throw 'Packaged console did not reproduce DEMO' }
    } finally {
        $cliRule | Remove-NetFirewallRule
    }
} finally {
    $rule | Remove-NetFirewallRule
}
