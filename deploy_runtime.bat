@echo off
rem Deploy OSG runtime (DLLs, plugins, bridge DLL, assets) next to the built exe.
rem Usage: deploy_runtime.bat <output_dir>
setlocal

set OUT=%~1
if "%OUT%"=="" (
    echo [ERROR] output dir not specified
    exit /b 1
)
rem accept both D:\xxx and /d/xxx style paths (Git Bash / MSYS style from qmake)
if "%OUT:~0,1%"=="/" set "OUT=%OUT:~1%"
set "OUT=%OUT:/=\%"
if not exist "%OUT%" mkdir "%OUT%"

set PROJECT_DIR=%~dp0
if not defined OSG_BIN set "OSG_BIN=D:\Work\OSG\bulid\bin"
if not defined OSG_PLUGINS set "OSG_PLUGINS=%OSG_BIN%\osgPlugins-3.6.5"
if not defined OSG_THIRD_BIN set "OSG_THIRD_BIN=D:\Work\OSG\3rdParty_x64\3rdpartyVs2022x64\3rdparty\bin"
set THIRD_BIN=%OSG_THIRD_BIN%

rem bridge DLL
xcopy /Y /D /Q "%PROJECT_DIR%osg_bridge\osg_bridge.dll" "%OUT%\" >nul

rem OSG core DLLs (Release)
for %%F in (osg161-osg.dll osg161-osgDB.dll osg161-osgGA.dll osg161-osgText.dll osg161-osgUtil.dll osg161-osgViewer.dll ot21-OpenThreads.dll) do (
    xcopy /Y /D /Q "%OSG_BIN%\%%F" "%OUT%\" >nul
)

rem third-party runtime DLLs
for %%F in (zlib.dll libpng16.dll) do (
    xcopy /Y /D /Q "%THIRD_BIN%\%%F" "%OUT%\" >nul
)

rem OSG plugins (.osg reader, serializers, jpeg/png image readers)
if not exist "%OUT%\osgPlugins-3.6.5" mkdir "%OUT%\osgPlugins-3.6.5"
for %%F in (osgdb_osg.dll osgdb_serializers_osg.dll osgdb_deprecated_osg.dll osgdb_jpeg.dll osgdb_png.dll) do (
    xcopy /Y /D /Q "%OSG_PLUGINS%\%%F" "%OUT%\osgPlugins-3.6.5\" >nul
)

rem scene assets
if not exist "%OUT%\assets" mkdir "%OUT%\assets"
xcopy /Y /D /Q "%PROJECT_DIR%assets\*" "%OUT%\assets\" >nul

rem scene assistant config (API endpoint / model); never copy the local API key file
if not exist "%OUT%\config" mkdir "%OUT%\config"
xcopy /Y /D /Q "%PROJECT_DIR%config\scene_assistant.json" "%OUT%\config\" >nul

echo [deploy] OSG runtime deployed to %OUT%
exit /b 0
