# sync-build.ps1 - puts a NeuralChain build zip into your local clone of the GitHub repo and pushes it, which
# starts the Windows (and Linux) build on GitHub.
#
#   powershell -ExecutionPolicy Bypass -File sync-build.ps1 -Zip "$HOME\Downloads\NeuralChain-0.6.zip"
#
# The repo folder is mirrored from the zip: files that are not in the zip are deleted from the repo (so stale
# files from older versions disappear). Your .git folder and the build folder are kept.
param(
    [string]$Zip  = (Get-ChildItem "$HOME\Downloads\NeuralChain-*.zip" | Sort-Object LastWriteTime | Select-Object -Last 1).FullName,
    [string]$Repo = "$HOME\source\NeuralChain"
)

if (-not $Zip -or -not (Test-Path $Zip)) { throw "Zip not found: $Zip" }
if (-not (Test-Path (Join-Path $Repo ".git"))) { throw "Not a git clone: $Repo (git clone https://github.com/<you>/NeuralChain.git there first)" }

$tmp = Join-Path $env:TEMP "neuralchain-unzip"
Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
Expand-Archive -Path $Zip -DestinationPath $tmp -Force

# the zip holds one folder (NeuralChain\...) or the files directly
$dirs = @(Get-ChildItem $tmp -Directory)
$src = if ($dirs.Count -eq 1 -and -not (Test-Path (Join-Path $tmp "CMakeLists.txt"))) { $dirs[0].FullName } else { $tmp }
if (-not (Test-Path (Join-Path $src "CMakeLists.txt"))) { throw "No CMakeLists.txt in the zip - is it a NeuralChain build?" }

robocopy $src $Repo /MIR /XD .git build /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }

Set-Location $Repo
git add -A
git commit -m "Sync from $(Split-Path $Zip -Leaf)"
if ($LASTEXITCODE -ne 0) { Write-Host "Nothing changed."; exit 0 }
git push
$web = (git remote get-url origin) -replace '\.git$', '' -replace '^git@github.com:', 'https://github.com/'
Write-Host "Pushed. The build runs at: $web/actions"
