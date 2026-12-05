@echo off
rem 一键把编译好的 mdpreview.dll 装进 notepad--（自动请求管理员权限）
setlocal
set "DLL=%~dp0bin\mdpreview.dll"
set "DEST=C:\Program Files\notepad--\plugin\mdpreview.dll"

if not exist "%DLL%" (
	echo [X] 没找到 bin\mdpreview.dll
	echo     请先把 GitHub Actions 下载的 mdpreview.dll 放到 bin 目录下。
	pause
	exit /b 1
)

net session >nul 2>&1
if errorlevel 1 (
	echo 需要管理员权限，正在重新启动...
	powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
	exit /b
)

copy /y "%DLL%" "%DEST%"
if errorlevel 1 (
	echo [X] 复制失败，请确认 notepad-- 已完全退出。
	pause
	exit /b 1
)

echo [OK] 已安装到 %DEST%
echo      请完全退出并重启 notepad--，然后从插件菜单打开 Markdown Preview。
pause