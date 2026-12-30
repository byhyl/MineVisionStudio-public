param(
    [string]$Dataset="$HOME\Desktop\ExampleDataset",
    [string]$Python="$HOME\anaconda3\envs\mvs-python\python.exe",
    [switch]$SkipScan
)
$ErrorActionPreference='Stop'
if (!$env:MVS_DOM_CENTER -or $env:MVS_DEM_CENTER -notmatch '^-?[0-9]+([.][0-9]+)?$') {
    throw 'Set MVS_DOM_CENTER and MVS_DEM_CENTER to the expected center pixel values.'
}
Set-Location "$PSScriptRoot/.."
$exe=(Resolve-Path 'dist/MineVisionStudio_V2/MineVisionStudio.exe').Path
$inputs=@('DOM/image.tif','DSM/elevation.tif','LiDAR/points.las') |
    ForEach-Object { (Resolve-Path -LiteralPath (Join-Path $Dataset $_)).Path }
if(!$SkipScan){
    & $Python -I -B -X utf8 tests/real.py build/v2-raw @inputs "$Dataset/compressed.laz" "$Dataset/surface.tif"
    if($LASTEXITCODE){throw "Raw comparison failed ($LASTEXITCODE)"}
}
$out=Join-Path (Get-Location).Path 'build/v2-real'
$env:MVS_INPUTS=$inputs -join ';'
$env:Path="$env:WINDIR\System32;$env:WINDIR"
$env:QT_PLUGIN_PATH=$null
$env:QT_QPA_PLATFORM_PLUGIN_PATH=$null
$env:PYTHONHOME=$null
$env:PYTHONPATH=$null
$env:MVS_BENCH=$null
$env:MVS_REOPEN=$null
$env:MVS_REAL='1'
foreach($mode in 'import','reopen'){
    if($mode -eq 'reopen'){
        $env:MVS_REAL=$null
        $env:MVS_REOPEN='1'
    }
    $proc=Start-Process -FilePath $exe -ArgumentList "--verify `"$out`"" -PassThru -Wait -WorkingDirectory $env:TEMP
    Write-Output "$mode exit $($proc.ExitCode)"
    if($proc.ExitCode -ne 0){throw "GUI $mode failed $($proc.ExitCode)"}
}

& $Python -I -B -X utf8 tests/check_pick.py "$out/real-gui.txt" $inputs[2]
if ($LASTEXITCODE) { throw "Original point verification failed" }
