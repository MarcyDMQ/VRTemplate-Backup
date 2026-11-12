param(
    [string]$ProjectRoot = $PSScriptRoot
)

$ErrorActionPreference = 'Stop'
$projectPath = (Resolve-Path -LiteralPath $ProjectRoot).Path
$modelName = 'gemma-3-4b-it-Q4_K_M.gguf'
$expectedHash = 'BE49949E48422E4547B00AF14179A193D3777EEA7FBBD7D6E1B0861304628A01'
$modelDirectory = Join-Path $projectPath 'Plugins/GoldenFruitDialogue/ThirdParty/LocalLLM/models'
$modelPath = Join-Path $modelDirectory $modelName

if (Test-Path -LiteralPath $modelPath -PathType Leaf) {
    if ((Get-FileHash -LiteralPath $modelPath -Algorithm SHA256).Hash -ne $expectedHash) {
        throw "A different model already exists at '$modelPath'. Move it aside before restoring the backup."
    }
    Write-Output "Verified existing model: $modelPath"
    return
}

$partsDirectory = Join-Path $projectPath 'Backup/LocalLLM'
$parts = @(
    @{ Name = "$modelName.part01"; Size = 1250000000L }
    @{ Name = "$modelName.part02"; Size = 1239757856L }
)
foreach ($part in $parts) {
    $partPath = Join-Path $partsDirectory $part.Name
    $partFile = Get-Item -LiteralPath $partPath -ErrorAction SilentlyContinue
    if (-not $partFile -or $partFile.Length -ne $part.Size) {
        throw "Missing or incomplete LFS part '$partPath'. Run 'git lfs pull' from the project folder."
    }
}

$null = New-Item -ItemType Directory -Force -Path $modelDirectory
$temporaryPath = "$modelPath.$([Guid]::NewGuid()).tmp"
try {
    $output = [IO.File]::Open($temporaryPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try {
        foreach ($part in $parts) {
            $inputStream = [IO.File]::OpenRead((Join-Path $partsDirectory $part.Name))
            try {
                $inputStream.CopyTo($output)
            } finally {
                $inputStream.Dispose()
            }
        }
    } finally {
        $output.Dispose()
    }

    if ((Get-FileHash -LiteralPath $temporaryPath -Algorithm SHA256).Hash -ne $expectedHash) {
        throw 'The restored model failed its SHA-256 check.'
    }
    [IO.File]::Move($temporaryPath, $modelPath)
    Write-Output "Restored and verified model: $modelPath"
} finally {
    if (Test-Path -LiteralPath $temporaryPath -PathType Leaf) {
        Remove-Item -LiteralPath $temporaryPath
    }
}
