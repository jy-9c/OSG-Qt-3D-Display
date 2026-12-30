@echo off
rem Build osg_bridge.dll with MSVC, then create MinGW import lib libosg_bridge.a with dlltool.
rem Requirements: D:\Work\OSG (Release libs/headers), D:\Work\VS (vcvars64.bat), Qt MinGW dlltool.
setlocal

set BRIDGE_DIR=%~dp0
set BRIDGE_DIR=%BRIDGE_DIR:~0,-1%
if not defined OSG_ROOT set "OSG_ROOT=D:\Work\OSG\bulid"
if not defined VCVARS set "VCVARS=D:\Work\VS\VisualStudio\VC\Auxiliary\Build\vcvars64.bat"
if not defined DLLTOOL set "DLLTOOL=D:\Work\Qt\Qtsoftware\Tools\mingw1510_64\bin\dlltool.exe"

if not exist "%VCVARS%" (
    echo [ERROR] vcvars64.bat not found: %VCVARS%
    exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 (
    echo [ERROR] failed to initialize MSVC environment
    exit /b 1
)

cd /d "%BRIDGE_DIR%"
cl /nologo /EHsc /O2 /MD /utf-8 /LD /DOSGB_BUILDING_DLL /I"%OSG_ROOT%\include" /I"%BRIDGE_DIR%" osg_bridge.cpp /link /LIBPATH:"%OSG_ROOT%\lib" OpenThreads.lib osg.lib osgDB.lib osgGA.lib osgUtil.lib osgViewer.lib osgText.lib opengl32.lib user32.lib gdi32.lib /OUT:osg_bridge.dll /IMPLIB:osg_bridge.lib /PDB:osg_bridge.pdb
if errorlevel 1 (
    echo [ERROR] cl/link failed
    exit /b 1
)

"%DLLTOOL%" -d osg_bridge.def -l libosg_bridge.a -D osg_bridge.dll
if errorlevel 1 (
    echo [ERROR] dlltool failed
    exit /b 1
)

echo [OK] osg_bridge.dll / libosg_bridge.a generated in %BRIDGE_DIR%
exit /b 0
