@echo off
for /f "tokens=2*" %%a in ('reg query "HKLM\SOFTWARE\Microsoft\VisualStudio\SxS\VS7" /v "10.0" 2^>nul ^| find "10.0"') do set "VS100COMNTOOLS=%%b"
if not defined VS100COMNTOOLS for /f "tokens=2*" %%a in ('reg query "HKLM\SOFTWARE\Wow6432Node\Microsoft\VisualStudio\SxS\VS7" /v "10.0" 2^>nul ^| find "10.0"') do set "VS100COMNTOOLS=%%b"
if not defined VS100COMNTOOLS echo ERROR: VS2010 no encontrado & exit /b 1
call "%VS100COMNTOOLS%\..\..\VC\bin\vcvars32.bat"

:: --- CONFIGURACIÓN ---
set PROJECT="Salvia.vcxproj"
set PLATFORM="Xbox 360"
set PLATFORM_WIN="Win32"
:: Cambiado a /v:q (Quiet) y añadido /noconlog para evitar banners
set MS_OPTS=/t:Rebuild /p:Platform=%PLATFORM% /v:q /nologo /clp:NoSummary /p:DeployOnBuild=false
set MS_OPTS_WIN=/t:Rebuild /p:Platform=%PLATFORM_WIN% /v:q /nologo /clp:NoSummary /p:DeployOnBuild=false

set CORES=Release_dynamic

md Distro360
md DistroWin

echo =======================================================
echo Compilando
echo =======================================================

for %%C in (%CORES%) do (
    echo [+] Procesando: %%C...
    
    :: Ejecutamos y mandamos la salida estándar a NUL
    msbuild %PROJECT% %MS_OPTS% /p:Configuration=%%C > nul
	msbuild %PROJECT% %MS_OPTS_WIN% /p:Configuration=%%C > nul
)

echo.
echo =======================================================
echo [OK] TODOS LOS NUCLEOS COMPLETADOS
echo =======================================================

pause
exit /b 0

:error
echo.
echo [!] Compilacion abortada.
pause
exit /b 1
