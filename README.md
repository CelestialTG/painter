# Painter — живопись по картинке (C++ / Qt 6)

Загружаете картинку, задаёте **2 стороны** (ширину и высоту), настраиваете палитру —
приложение «думает» несколько секунд (выделяет палитру цветов, k-means), **разбивает
изображение на фон и цвета**, а потом анимированно **рисует** мазками в рабочей зоне.

## Возможности
- Открытие картинки кнопкой или **drag & drop** в окно
- 2 стороны (ширина × высота), режимы вписывания: обрезать / вписать / растянуть
- Палитра: размер (4–24 цвета), качество: Быстро / Обычно / Детально
- Строки **HEX без #** (RRGGBB), кнопка `Copy` у каждого цвета и `Все HEX` в буфер
- Фон: из картинки или свой HEX-код
- Сид (повторяемый результат) + кнопка «Случайный»
- **Пресеты**: сохранение/загрузка/удаление настроек (JSON в папке `presets/`)
- Старт / Пауза / Стоп, прогресс «думания» и «рисования», покрытие и размер мазка
- Скорость рисования (мазков/с), экспорт PNG в любой момент
- Тёмная тема, счётчик времени (обдумывание / рисование)

## Запуск
Двойной клик: `Запуск.bat` (или `painter-build\Painter.exe` — портируемый, DLL рядом).

## Сборка (Windows)
Важно: папка сборки должна быть **без кириллицы** (moc Qt не пишет в такие пути).

```powershell
cmake -S "C:\Users\wb\Documents\Проект по умолчанию\painter" `
      -B "C:\Users\wb\Documents\painter-build" -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe `
      -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64
cmake --build "C:\Users\wb\Documents\painter-build" -j
& "C:\Qt\6.8.3\mingw_64\bin\windeployqt.exe" "C:\Users\wb\Documents\painter-build\Painter.exe"
```

## Проверка без окна
```powershell
cd $env:TEMP
C:\Users\wb\Documents\painter-build\Painter.exe --selftest
# SELFTEST OK THINK_MS_... SAVED=selftest.png
```

## Файлы
- `src/Pipeline.*` — настройки, k-means-палитра, план мазков (поток «думания»)
- `src/PaintCanvas.*` — холст и анимация отрисовки
- `src/MainWindow.*` — окно, панель, HEX, пресеты, экспорт
- `src/main.cpp` — точка входа, тёмная тема, `--selftest`
