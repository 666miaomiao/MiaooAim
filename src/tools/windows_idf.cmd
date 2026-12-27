@echo off
setlocal EnableExtensions DisableDelayedExpansion
for /f "tokens=2 delims=:" %%C in ('chcp') do set "oldcp=%%C"
chcp 65001 >nul
call :run %1
set "result=%errorlevel%"
if defined oldcp chcp %oldcp% >nul
exit /b %result%

:run
if not exist "CMakeLists.txt" goto :source
if not exist "src\tools\windows_build.py" goto :source
if not exist "version.json" goto :source
set "ready="
if defined IDF_PATH if defined IDF_PYTHON_ENV_PATH if "%ESP_IDF_VERSION%"=="5.5" set "ready=1"
if not defined IDF_PATH (
    if defined IDF_TOOLS_PATH call :locate "%IDF_TOOLS_PATH%"
    if not defined IDF_PATH call :locate "C:\Espressif"
    if not defined IDF_PATH call :locate "D:\Espressif"
    if not defined IDF_PATH call :locate "%USERPROFILE%\.espressif"
)
if not defined IDF_PATH goto :missing
if not exist "%IDF_PATH%\tools\idf.py" goto :missing
if not exist "%IDF_PATH%\export.bat" goto :missing
if not defined IDF_TOOLS_PATH if exist "%IDF_PATH%\..\..\python_env\" for %%D in ("%IDF_PATH%\..\..") do set "IDF_TOOLS_PATH=%%~fD"
if not defined IDF_TOOLS_PATH set "IDF_TOOLS_PATH=%USERPROFILE%\.espressif"
if not defined IDF_PYTHON_ENV_PATH (
    if exist "%IDF_TOOLS_PATH%\python_env\idf5.5_py3.11_env\Scripts\python.exe" set "IDF_PYTHON_ENV_PATH=%IDF_TOOLS_PATH%\python_env\idf5.5_py3.11_env"
    for /d %%P in ("%IDF_TOOLS_PATH%\python_env\idf5.5_py*_env") do if not defined IDF_PYTHON_ENV_PATH if exist "%%~fP\Scripts\python.exe" set "IDF_PYTHON_ENV_PATH=%%~fP"
)
if not defined IDF_PYTHON_ENV_PATH goto :missing
if not exist "%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" goto :missing
set "PYTHONHOME="
set "PYTHONPATH="
set "PYTHONNOUSERSITE=1"
set "PYTHONDONTWRITEBYTECODE=1"
set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8"
set "PATH=%IDF_PYTHON_ENV_PATH%\Scripts;%PATH%"
if not defined ready (
    for /d %%G in ("%IDF_TOOLS_PATH%\tools\idf-git\*") do if exist "%%~fG\cmd\git.exe" set "PATH=%%~fG\cmd;%PATH%"
    echo 正在载入 ESP-IDF 编译环境，请稍候...
    set "ESP_IDF_VERSION="
    call "%IDF_PATH%\export.bat"
    if errorlevel 1 goto :missing
)
if not defined ESP_IDF_VERSION goto :missing
"%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" -B src\tools\windows_build.py %1
exit /b %errorlevel%

:locate
if not exist "%~1\frameworks\esp-idf-v5.5.4\tools\idf.py" exit /b 1
set "IDF_TOOLS_PATH=%~1"
set "IDF_PATH=%~1\frameworks\esp-idf-v5.5.4"
exit /b 0

:source
echo [错误] 请完整解压 GitHub main 源码 ZIP，保留 src 文件夹，勿只复制单个脚本。
exit /b 1

:missing
echo [错误] 未能载入 ESP-IDF 5.5.4。请从开始菜单打开 ESP-IDF PowerShell。
echo 在该终端运行 idf.py --version，确认是 v5.5.4 后，在工程根目录重新运行脚本。
echo 安装和排查步骤见 docs\RELEASE.md
exit /b 1
