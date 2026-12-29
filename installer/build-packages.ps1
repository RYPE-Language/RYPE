# Build the optional package helper. No CGO or third-party Go modules.
param(
    [ValidateSet('windows-amd64','windows-arm64','linux-amd64','linux-arm64','darwin-amd64','darwin-arm64')]
    [string[]]$Targets = @('windows-amd64','windows-arm64','linux-amd64','linux-arm64','darwin-amd64','darwin-arm64')
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..").Path
$go = "$root\target\go\bin\go.exe"
if (!(Test-Path -LiteralPath $go)) { $go = (Get-Command go -CommandType Application).Source }
$dest = "$root\target\package-tools"
[void][IO.Directory]::CreateDirectory($dest)
$old = @{}
Push-Location -LiteralPath "$root\src\packages"
try {
    foreach ($key in 'GOOS','GOARCH','CGO_ENABLED','GOTOOLCHAIN') {
        $old[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
    }
    $env:CGO_ENABLED = '0'
    $env:GOTOOLCHAIN = 'local'
    $goRoot = & $go env GOROOT
    if ($LASTEXITCODE) { throw 'Go 1.25 or newer is required to build rype-package.' }
    Copy-Item -LiteralPath "$goRoot\LICENSE" -Destination "$dest\GO-LICENSE.txt"
    foreach ($target in $Targets) {
        $env:GOOS, $env:GOARCH = $target.Split('-')
        $file = switch ($target) {
            'windows-amd64' { "$root\target\release\rype-package.exe" }
            'windows-arm64' { "$root\target\setup-arm64\rype-package.exe" }
            default { "$dest\$target\rype-package" }
        }
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $file))
        & $go build -buildvcs=false -trimpath '-ldflags=-s -w' -o $file .
        if ($LASTEXITCODE) { throw "Cannot build rype-package for $target" }
        Write-Output $file
    }
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key], 'Process') }
    Pop-Location
}
