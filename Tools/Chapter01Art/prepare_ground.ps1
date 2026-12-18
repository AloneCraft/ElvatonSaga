# 生成済みのUEエディタービルドの定義を使い、検証用のコンパイルとリンクを別工程にする。
param([string]$ue='G:/Program Files/Epic Games/UE_5.8/Engine')
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$lab=(Resolve-Path -LiteralPath $PWD.Path).Path
$scratch=(Resolve-Path -LiteralPath (Join-Path $root 'Work/Scratch')).Path
$relative=[IO.Path]::GetRelativePath($scratch,$lab)
if([IO.Path]::IsPathRooted($relative) -or $relative -match '^\.\.(?:[\\/]|$)' -or
   $lab -notmatch '[\\/]Work[\\/]Scratch[\\/]PaintLab$' -or
   !(Test-Path -LiteralPath (Join-Path $lab 'ElvatonSaga.uproject') -PathType Leaf)){
    throw '本体の Work/Scratch にある PaintLab 専用コピーで実行してください'
}
Copy-Item (Join-Path $PSScriptRoot 'Ground.cpp') .
$b=(Resolve-Path (Join-Path $root 'Intermediate/Build/Win64/x64/UnrealEditor/Development/EvsWorldEditor')).Path
$base="$ue/Intermediate/Build/Win64/x64/UnrealEditor/Development"
$vc='C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/14.50.35717'
$kits='C:/Program Files (x86)/Windows Kits/10/Lib/10.0.26100.0'
$opts=Get-Content "$b/EvsWorldEditor.Shared.rsp"|Where-Object {$_ -notmatch '^/c$|^/GL$|^/Z7$|^/errorReport:'}
$opts+='/FI"'+$b+'/Definitions.EvsWorldEditor.h"'
$opts+='/I"'+(Resolve-Path (Join-Path $root 'Intermediate/Build/Win64/x64/ElvatonSagaEditor/Development/UnrealEd')).Path+'"'
$opts+='/errorReport:none'
$opts+=@('/c','/TP','/GR-','/std:c++20','/wd5054',('/Fo"'+$PWD.Path+'/Ground.obj"'))
$opts+='"'+$PWD.Path+'/Ground.cpp"'
$opts|Set-Content ground.rsp -Encoding ascii
$opts=@('/DLL','Ground.obj')
$opts+='/OUT:"'+$PWD.Path+'/Ground.dll"'
$opts+='/IMPLIB:"'+$PWD.Path+'/Ground.lib"'
foreach($l in "$vc/lib/x64","$kits/ucrt/x64","$kits/um/x64"){$opts+='/LIBPATH:"'+$l+'"'}
foreach($lib in 'Core','CoreUObject','Engine','Landscape'){$opts+='"'+$base+'/'+$lib+'/UnrealEditor-'+$lib+'.lib"'}
$opts|Set-Content link.rsp -Encoding ascii
$s=[pscustomobject]@{
 policyVersion='1';agent='evs-ground';application='MSVC';operation='compile';classification='A';method='cli'
 requiresUserInput=$false;mayActivateWindow=$false;memoryPressureCancel=$true
 executable='';arguments=@();workingDirectory=''
 resources=@(@{id="workspace:$root";mode='S'},@{id="workspace:$($PWD.Path)";mode='X'},@{id="build-dir:$($PWD.Path)";mode='X'},@{id='cpu:heavy';mode='X'})
 waitTimeoutSeconds=1800;runTimeoutSeconds=600
}
$s.operation='compile';$s.workingDirectory="$ue/Source";$s.executable="$vc/bin/Hostx64/x64/cl.exe";$s.arguments=@('@'+$PWD.Path+'\ground.rsp')
$s|ConvertTo-Json -Depth 6|Set-Content compile.json -Encoding UTF8



$s.operation='link';$s.workingDirectory=$PWD.Path;$s.executable="$vc/bin/Hostx64/x64/link.exe";$s.arguments=@('@link.rsp')
$s|ConvertTo-Json -Depth 6|Set-Content link.json -Encoding UTF8
