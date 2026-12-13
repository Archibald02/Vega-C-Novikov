$ErrorActionPreference = 'Stop'
$version = (Get-Content build/app-version.txt -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid release version' }
$compiler = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe'
if (-not (Test-Path -LiteralPath $compiler)) {
    choco install innosetup --yes --no-progress --version=6.4.3
    if ($LASTEXITCODE -ne 0) { throw 'Inno Setup installation failed' }
}
& $compiler "/DAppVersion=$version" '.github/scripts/setup.iss'
if ($LASTEXITCODE -ne 0) { throw 'Setup compilation failed' }
$asset = "QuantPriceLive-$version-Setup-x64.exe"
$setup = (Resolve-Path "release-output/$asset").Path
$root = Join-Path $env:RUNNER_TEMP ("qpl-setup-" + [guid]::NewGuid().ToString('N'))
function Invoke-CheckedProcess([string]$Binary, [string]$Parameters) {
    $process = Start-Process -FilePath $Binary -ArgumentList $Parameters -PassThru
    if (-not $process.WaitForExit(90000)) {
        Stop-Process -Id $process.Id -Force
        throw 'Installer check timed out'
    }
    if ($process.ExitCode -ne 0) { throw "Failure in $Binary" }
}
Invoke-CheckedProcess $setup "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR=`"$root`""
$manifest = Get-Content (Join-Path $root 'VERSION.json') -Raw | ConvertFrom-Json
if ($manifest.version -ne $version -or $manifest.commit -ne $env:GITHUB_SHA) { throw 'Wrong installed revision' }
$prefix = (Resolve-Path dist).Path
Get-ChildItem $prefix -File -Recurse | ForEach-Object {
    $relative = [System.IO.Path]::GetRelativePath($prefix, $_.FullName)
    $installed = Join-Path $root $relative
    if ((Get-FileHash -LiteralPath $installed).Hash -ne (Get-FileHash -LiteralPath $_.FullName).Hash) {
        throw "Installed file mismatch in $relative"
    }
}
$env:QT_QPA_PLATFORM = 'offscreen'
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
Remove-Item Env:QT_PLUGIN_PATH -ErrorAction SilentlyContinue
Invoke-CheckedProcess (Join-Path $root 'quant_price_live.exe') '--studio-test'
Invoke-CheckedProcess (Join-Path $root 'unins000.exe') '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART'
if (Test-Path -LiteralPath (Join-Path $root 'quant_price_live.exe')) { throw 'Uninstall did not remove executable' }
$hash = (Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash.ToLowerInvariant()
& ./tools/verify_update.ps1 -Path $setup -Sha256 $hash
$rejected = $false
try {
    & ./tools/verify_update.ps1 -Path $setup -Sha256 ('0' * 64)
} catch {
    $rejected = $_.Exception.Message -eq 'SHA-256 mismatch'
}
if (-not $rejected) { throw 'Update check failed to reject an incorrect digest' }
Set-Content -LiteralPath "$setup.sha256" -Value "$hash  $asset" -Encoding ascii
