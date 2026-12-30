param([ValidateSet('Debug','Release','RelWithDebInfo')]$Config='Release')
$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot/.."
$env:Path="$HOME\anaconda3\envs\mvs-sdk\Library\bin;$env:Path"
cmake --preset win
if($LASTEXITCODE){throw 'configure'}
cmake --build --preset $Config
if($LASTEXITCODE){throw 'build'}
ctest --test-dir build/win -C $Config --output-on-failure
if($LASTEXITCODE){throw 'tests'}
if($Config -eq 'Release'){
 cmake --install build/win --config Release --prefix dist/MineVisionStudio_V2
 if($LASTEXITCODE){throw 'install'}
 & "$HOME\anaconda3\envs\mvs-sdk\python.exe" -I -B scripts/deploy.py
 if($LASTEXITCODE){throw 'deploy'}
}
