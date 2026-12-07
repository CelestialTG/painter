@echo off
set "EXE=%~dp0..\painter-build\Painter.exe"
if not exist "%EXE%" (
  echo Не найден: %EXE%
  echo Сначала соберите проект - см. README.md
  pause
  exit /b 1
)
start "" "%EXE%"
