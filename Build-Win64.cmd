@echo off
setlocal DisableDelayedExpansion
set "VCP_ROOT=%~dp0"
echo Vertex Color Paint - build for your Win64 Unreal Editor
echo Requires Visual Studio 2022 with Game development with C++ and a Windows SDK.
echo Paste the trusted UE installation folder containing Engine, then press Enter.
echo Example folder name: UE_5.8
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$ue=(Read-Host 'Unreal Engine folder').Trim().Trim([char]34);" ^
  "if ($ue -notmatch '^[A-Za-z]:[\\/]' -or ($ue+$env:VCP_ROOT) -match '[%%!&|<>^\x22]') {throw 'Use a local drive and simple folder names.'};" ^
  "$builder=Join-Path $ue 'Engine\Build\BatchFiles\Build.bat';" ^
  "if (!(Test-Path -LiteralPath $builder -PathType Leaf)) {throw 'Cannot find Engine\Build\BatchFiles\Build.bat. Choose the folder above Engine.'};" ^
  "$src=Join-Path $env:VCP_ROOT 'VertexColorPaint';" ^
  "$build=Join-Path $env:VCP_ROOT ('Build-'+[guid]::NewGuid().ToString('N').Substring(0,8));" ^
  "$stage=Join-Path $build 'Host\Plugins\VertexColorPaint'; $out=Join-Path $build 'VertexColorPaint';" ^
  "if (Test-Path -LiteralPath $build) {throw 'Output already exists. Run again.'};" ^
  "[void][IO.Directory]::CreateDirectory($stage);" ^
  "foreach ($part in 'VertexColorPaint.uplugin','Content','Resources','Source','LICENSE.txt') {Copy-Item -LiteralPath (Join-Path $src $part) -Destination $stage -Recurse};" ^
  "$plugin=Join-Path $stage 'VertexColorPaint.uplugin';" ^
  "if (Test-Path -LiteralPath $out) {throw 'Output already exists.'};" ^
  "$project=Join-Path $build 'Host\PaintHost.uproject';" ^
  "@{FileVersion=3;Plugins=@(@{Name='VertexColorPaint';Enabled=$true})} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $project -Encoding ASCII;" ^
  "& $builder UnrealEditor Win64 Development ('-Project='+$project) ('-Plugin='+$plugin) -WaitMutex -NoHotReloadFromIDE -NoXGE -MaxParallelActions=4 -NoUBA -NoSharedPCH ('-Log='+(Join-Path $build 'Build.log'));" ^
  "if ($LASTEXITCODE -ne 0) {throw 'Build failed. Check the Unreal build log above.'};" ^
  "[void][IO.Directory]::CreateDirectory((Join-Path $out 'Binaries\Win64'));" ^
  "foreach ($part in 'VertexColorPaint.uplugin','Content','Resources','Source','LICENSE.txt') {Copy-Item -LiteralPath (Join-Path $stage $part) -Destination $out -Recurse};" ^
  "foreach ($file in 'Binaries\Win64\UnrealEditor-VertexColorPaint.dll','Binaries\Win64\UnrealEditor.modules') {Copy-Item -LiteralPath (Join-Path $stage $file) -Destination (Join-Path $out $file)};" ^
  "foreach ($file in 'Binaries\Win64\UnrealEditor-VertexColorPaint.dll','Binaries\Win64\UnrealEditor.modules','VertexColorPaint.uplugin','Content\MF_SurfaceMask.uasset','Content\M_ThreeLayers.uasset','Content\M_BrushPreview.uasset','Resources\02.png') {if (!(Test-Path -LiteralPath (Join-Path $out $file) -PathType Leaf)) {throw ('Missing '+$file)}};" ^
  "Write-Host 'SUCCESS - Copy this entire folder into your project Plugins folder:'; Write-Host $out"
set "result=%errorlevel%"
if not "%result%"=="0" echo No plugin was installed. Check the error above.
pause
exit /b %result%
