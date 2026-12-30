$ErrorActionPreference='Stop'
Set-Location "$PSScriptRoot/.."
$root=(Get-Location).Path
$exe=Join-Path $root 'dist/MineVisionStudio_V2/MineVisionStudio.exe'
$env:Path="$env:WINDIR\System32;$env:WINDIR"
$env:QT_PLUGIN_PATH=$null
$env:QT_QPA_PLATFORM_PLUGIN_PATH=$null
$env:PYTHONHOME=$null
$env:PYTHONPATH=$null
foreach($n in -2,0,100000,500000,1000000,5000000){
    $out=if($n -gt 0){"$root/build/v2-performance"}else{"$root/build/v2-regression"}
    $proc=Start-Process -FilePath $exe -ArgumentList "--verify `"$out`" $n" -PassThru -Wait -WorkingDirectory $env:TEMP
    if($proc.ExitCode -ne 0){throw "GUI $n failed $($proc.ExitCode)"}
    Get-Content "$out/gui$n.txt"
}
