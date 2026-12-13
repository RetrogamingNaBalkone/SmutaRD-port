# Windows — окно SDL2 и вывод сцены (A07, A11, A15)

Статус: рабочий прототип проверен на Windows x64. Исходная ревизия 3d3a3ed.

## Цель и границы

Собрать и запустить программу на Windows с установленными данными в smuta/ и rd/. Передать обоим рендерам одну сцену и камеру.

## Контекст и входы

[План](../plan.md), [передача](../handoff.md), [образцы](../../analysis/originals-manifest.json). Для сравнения платформенных подходов используется соседний OGDoK. Уровни, ресурсы и пределы обзора исследуются отдельно для каждой игры.

## Работы и критерии готовности

Проверить сборку, выбор игры и рендера, запуск со сменой текущего каталога, программный вывод без GL и независимую подачу геометрии в OpenGL. Проверить кадры с данными обеих игр.

## Результаты и проверки

Сборка `build/windows/smutard.exe` читает данные из соседних `smuta/` и `rd/`. Сцена содержит геометрию, материалы, двери и объекты игры. Программный путь растеризует треугольники в памяти и выводит их через поверхность окна SDL2. Аппаратный путь передаёт вершины и текстуры в GL, применяет глубину и свет в шейдере. Для обоих путей работает общий игровой цикл. Сходство кадров с оригиналами проверялось на первых картах. Точное совпадение исходного растеризатора, анимаций и поведения всех объектов остаётся открытым.

### Сборка

В проверенном окружении использованы SDL2 2.32.10 x64, LLVM-MinGW и генератор MinGW Makefiles. Переменные ниже указывают на уже установленные инструменты этого компьютера.

```powershell
$bin = 'C:/Source/ShootanLauncher/artifacts/build/tools/native/w64devkit/bin'
$llvm = 'C:/Source/Smutabor/.tools/llvm-mingw-20261006-ucrt-x86_64/bin'
$env:PATH = "$bin;$env:PATH"
$sdk = "$env:LOCALAPPDATA/Programs/SDL2/SDL2-2.32.10/x86_64-w64-mingw32"
cmake -G 'MinGW Makefiles' -S . -B build/windows/cmake -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_COMPILER=$llvm/clang.exe" "-DCMAKE_CXX_COMPILER=$llvm/clang++.exe" "-DCMAKE_PREFIX_PATH=$sdk" "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=$pwd/build/windows"
cmake --build build/windows/cmake --parallel 8
```

Сборка и повторная проверка зависимостей завершились успешно. Clang выдаёт предупреждение о сравнении указателей в поставляемом stb_vorbis.c. Поставляемая SDL2.dll совпадает с библиотекой SDK. EXE импортирует SDL2, Shell32, Kernel32 и компоненты UCRT.

### Приёмка

- `node tools/research/verify-startup.cjs` подтвердил байты экспортированных инструкций, входы цикла, каталоги DAT и SHA-256 образцов. [A01](A01.md), [A02](A02.md).
- `py research/experiments/windows-runtime/matrix.py` запустил итоговый EXE из другого рабочего каталога на всех 30 вариантах «Смуты» и 11 картах Raising Dead. Для каждого варианта программный, OpenGL и GLES2-пути вернули код 0 и сохранили собственный кадр. Все 123 кадра прошли проверку на пустое изображение. При сравнении кадров рендеров после уменьшения до 64×48 наибольшая средняя абсолютная разница каналов RGB составила 1,01 и 1,57 из 255 соответственно. Кадры и сценарий хранятся локально. Драйвер звука во время прогона — SDL dummy.
- После сравнения с [кадрами оригиналов](A04.md) уточнены ориентация, фокус, игровое окно RD, глубинное освещение и материалы. [Геометрия](A03-world.md), [цвет и UV](A18-light.md), [двери](A16-doors.md).
- `research/experiments/windows-runtime/check-run.exe` проверил игровой цикл обеих игр в SDL dummy, меню и выбор сложности, WASD, вертикальный обзор, паузу и возобновление, выход и Continue после перезапуска. Для проверки перехода стенд поставил игрока на клетку выхода. Кадры получены из поверхности экземпляра игры. Журнал — `research/evidence/windows-runtime/dummy-ui/run.log`. Попытка проверки через захват рабочего стола не позволяла идентифицировать кадр программы, её результат исключён.
- Обе контрольные схватки завершились гибелью выбранного противника и уроном игроку. На стенде проверены подбор оружия и все загрузки карт. [Команды и границы сценариев](A16-gameplay.md). При ручной игре порт сохраняет начало уровня и инвентарь в раздельных каталогах. Совместимость с оригинальными сейвами не проверена.
- Проверены относительная мышь, включение и отключение мауслука, произвольные назначения клавиш, ограничения по высоте и виртуальный контроллер SDL2. [A12](A12-input.md). Меню доступны на двух языках. [A23](A23-front.md). Для звука проверены цифровые семплы и переходы по музыкальным трекам через тестовый аудиодрайвер. [A20/A21](A20-audio.md).
- Предыдущая сборка до переработки игрового меню: архив `artifacts/windows/SmutaRD-Windows-x64-prototype.zip` содержал EXE, SDL2.dll, руководство, лицензии и пустые каталоги игр. SHA-256 архива `7233c8ea5aea7b9af438997a2a89bd46450248526968feac8f785d7d5396c111`, EXE `0b6e38070f014fdddd1b9cb2a0cff4d87e648f43eb59186378dc23338a5e9fcc`. `py build/windows/pack.py` проверил список и байты записей ZIP, распаковал его и запустил обе игры с указанным корнем данных. Локальная сборка в build/windows уже содержит разложенные игровые ресурсы.

## Передача

Следующий рубеж A16/A17/A27 — пройти маршруты от старта до выхода обычным управлением, сопоставить патрули, триггеры, физику ступеней и тайминги атак с оригиналами. Дополнительно остаются проверка физического контроллера и полный перечень игровых текстов для S07. Windows-приёмка A33 и этапы Linux/ARM/PortMaster открыты.

## Интегрированная Windows-сборка с игровыми настройками

Исполняемый файл `build/windows/smutard.exe`, SHA-256 `8bbe79c82495a35c3ca05c75612c83457fd14f079e3a0ad8d1e0d9a0eca61991`. Архив `artifacts/windows/SmutaRD-Windows-x64-prototype.zip`, 1642468 байт, SHA-256 `7578c119babc46d7add3148ad65d2ab0adb47d4a23894caef1e8762f0012f3ba`. [Две чистые сборки](A31-windows-build.md) дали одинаковый архив. [После распаковки](A32-package.md) запущены обе игры.

На финальном цикле `py research/experiments/windows-runtime/matrix.py` проверено 123 запуска: 41 вариант карты в software, OpenGL и GLES2. Максимальная средняя абсолютная разница каналов между программным и аппаратным кадром после приведения к 64×48 составила 0,52/255 у «Смуты» и 0,43/255 у RD. [Прохождение первого уровня каждой игры](first-level-routes.md) и [проверка структуры остальных карт](campaign-paths.md) выполнены отдельно. Дополнительный локальный стенд `research/experiments/windows-runtime/additional-routes.cpp` прошёл в симуляции также «Смуту» 5 и RD 7, 9 и 10 из начального состояния соответствующего уровня. Журнал — `research/evidence/windows-runtime/additional-routes.log`. Это отдельные маршруты, а не последовательный прогон кампаний.

Проверки `check-gameplay`, `check-enemy-audio`, `check-ledges`, `check-walk`, `check-level-routes`, `check-notices` и `effect-check` прошли с ресурсами обеих установок. Проверены [меню и переключение рендера в игре](in-game-settings.md).

Сборка 12 декабря 2026 года включает автоматическое исправление 10-2, проверку слоёв объектов при движении врагов и высоты в дверях. Повторены игровые маршруты и запуск из архива в программном режиме. После восстановления прицела и расчёта попаданий повторены все 123 запуска командой `py research/experiments/windows-runtime/matrix.py`. Максимальные отклонения 0,52/255 и 0,43/255. Журнал в build/windows/effect-matrix.log. Архив заново проверен командой `py build/windows/pack.py`.

После уточнения [проекции попаданий и прицела](A17-effects.md) повторены четыре маршрута кампаний, проверки триггеров и уступов, 123 запуска на всех картах и проверка архива. Результаты прохождения сохранились.

После переноса [анимации течений и высоты камеры в портале](floor-triggers.md) повторены сборка CMake, check-ledges, check-world, check-gameplay, check-level-routes и четыре полных прохождения. Показатели финалов сохранились. Матрица из 123 запусков прошла, журнал build/windows/currents-matrix.log. Архив собран и проверен командой `py build/windows/pack.py`.

После переноса [анимации рук](A17-objects.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Все 123 запуска прошли, журнал build/windows/hands-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Обе игры запущены из распакованной сборки.

После переноса [активных кадров](A16-gameplay.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Все 123 запуска прошли, журнал build/windows/action-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Обе игры запущены из распакованной сборки.

После переноса [учёта запасов](A16-gameplay.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Все 123 запуска прошли, журнал build/windows/inventory-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Обе игры запущены из распакованной сборки.

После исправления [высоты контактов](A17-effects.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/overlap-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Обе игры запущены из распакованной сборки.

После обновления [порядка обработки кадра](floor-triggers.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/portal-contact-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Обе игры запущены из распакованной сборки. Повторены check-enemy-audio, check-walk, check-gameplay, check-ledges, check-portal-input и check-results. Четыре маршрута check-level-routes с прежними параметрами завершились с теми же результатами. Маршруты подают движение программно, не проверяют полный цикл ввода SDL.

После переноса [индикации урона](player-death.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/damage-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Проверены четыре маршрута симуляции, восемь путей выхода через SDL, check-enemy-audio, check-walk, check-ledges, check-gameplay и обе игры из распакованного архива.

После переноса [наклона камеры при гибели](player-death.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/death-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Повторены check-enemy-audio, check-walk, check-ledges, check-gameplay, check-level-routes с четырьмя кампаниями, check-results, check-portal-input и запуск обеих игр из распакованного архива.

После исправления [порядка разлёта](A17-effects.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/burst-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Проверены четыре кампании в симуляции, восемь путей завершения через SDL, check-enemy-audio, check-walk, check-ledges, check-gameplay и запуск обеих игр из распакованного архива.

После переноса [первого шага полёта](A17-effects.md) выполнены `cmake --build build/windows/cmake --parallel 8`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/launch-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Повторены [четыре кампании симуляции](campaign-paths.md), восемь путей завершения через SDL и запуск обеих игр из распакованного архива.

12 декабря 2026 года. После изменения [обработки команд у двери](A16-doors.md) собраны smutard и check-campaign, выполнены `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Пройдены 123 запуска, журнал build/windows/door-command-matrix.log. Максимальное среднее отклонение RGB между рендерами 0,52/255 и 0,43/255. Повторены [четыре кампании через главный цикл](campaign-results.md), check-portal-input, check-ledges, check-enemy-audio, check-walk, check-gameplay, check-results и обе игры из распакованного архива.

## 12 декабря 2026 года. Повторные проверки переходов и дверей

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [прохождения](campaign-results.md), `py research/experiments/windows-runtime/matrix.py` (123 запуска, максимум среднего расхождения RGB 0,52 и 0,43 соответственно), `py build/windows/pack.py`. Из архива проверены по три кадра на игру с локальными данными.

## 12 декабря 2026 года. Повторные атаки

После [изменения порядка полёта](A17-effects.md) повторены сборка smutard и check-campaign, `& tools/research/run-campaigns.ps1` и `py build/windows/pack.py`. В build/windows/campaign-runs/cd8537f756144942adec416f2aeeb9f5 подтверждены 123666 входных команд, 41 результат и четыре финальных меню при выборочной отрисовке. Извлечённый EXE запущен с локальными данными на три кадра для обеих игр. Матрица из 123 запусков относится к предыдущей сборке.

## 12 декабря 2026 года. Порядок атак и ходьба

Выполнены `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [прохождения SDL](campaign-results.md), check-enemy-audio, check-level-routes для первых уровней, check-hands, check-gameplay, check-walk, check-ledges через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил содержимое ZIP и по три программных кадра из распакованного EXE с локальными данными. Полная матрица рендеров для этого изменения не повторялась.

## 12 декабря 2026 года. Таймеры предметов

Повторены сборка smutard и check-campaign, [сверка FL](A17-effects.md) и `& tools/research/run-campaigns.ps1`. В build/windows/campaign-runs/3f19306a346e4df08175e30cbed155a2 четыре финальных меню после 128211 команд и 41 экрана итогов, отрисовка выборочная. `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска с первым кадром software/OpenGL/GLES2. Максимальное среднее расхождение RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил ZIP и запуск обеих игр с локальными данными.

## 12 декабря 2026 года. Обход видимых клеток

После изменения [обнаружения врагов](enemy-audio.md) пересобраны smutard и check-campaign. Пройдены [четыре кампании](campaign-results.md), check-visible-cells, check-enemy-audio, check-level-routes для первых уровней, check-gameplay, check-walk, check-hands и check-ledges. `py research/experiments/windows-runtime/matrix.py` прошёл 123 запуска на software/OpenGL/GLES2. Максимальное среднее расхождение RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` сверил состав и запуск из архива.

## 12 декабря 2026 года. Повторная проверка цели

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [проверки врагов](enemy-audio.md) и [кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2, максимум среднего расхождения RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил содержимое ZIP и запуск обеих игр из распакованного архива с локальными данными.

## 12 декабря 2026 года. Очередь действий и анимаций врагов

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены check-enemy-queue со [сравнением с EXE](A17-effects.md), check-enemy-audio, check-gameplay, check-walk, check-hands, check-ledges, check-level-routes на первых уровнях и [кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2, максимум среднего расхождения RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил содержимое ZIP и запуск обеих игр из распакованного архива с локальными данными.

## 12 декабря 2026 года. Полёт и попадания в очереди врагов

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены check-enemy-queue со [сравнением с EXE](A17-effects.md), check-enemy-audio, check-gameplay, check-walk, check-hands, check-ledges, check-level-routes на первых уровнях и [кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2, максимум среднего расхождения RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил содержимое ZIP и запуск обеих игр из распакованного архива с локальными данными.

## 12 декабря 2026 года. Руки и выстрелы игрока в общей очереди

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены check-enemy-queue со [сравнением с EXE](A17-effects.md), check-enemy-audio, check-gameplay, check-walk, check-hands, check-ledges, check-level-routes на первых уровнях и [кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2, максимум среднего расхождения RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил содержимое ZIP и запуск обеих игр из распакованного архива с локальными данными.

## 12 декабря 2026 года. Круговой выброс при гибели

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены check-enemy-queue со [сравнением с EXE](A17-effects.md), check-enemy-audio, check-impact-frames, check-gameplay, check-walk, check-hands, check-ledges, check-level-routes на первых уровнях и [кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2, максимум среднего расхождения RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил содержимое ZIP и запуск обеих игр из распакованного архива с локальными данными.

## 12 декабря 2026 года. Анимация гибели и выпадение предметов

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены check-enemy-queue со [сравнением с EXE](A17-effects.md), check-death, check-enemy-audio, check-impact-frames, check-gameplay, check-walk, check-hands, check-ledges, check-level-routes на первых уровнях и [кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2, максимум среднего расхождения RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил содержимое ZIP и запуск обеих игр из распакованного архива с локальными данными.

## 12 декабря 2026 года. Повторный вызов врага

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [сравнение очередей и звуков](enemy-audio.md), [кампании](campaign-results.md), check-level-routes для первых уровней, check-walk, check-hands, check-enemy-audio, check-ledges, check-impact-frames и check-gameplay. `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2. Максимальная средняя разница RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил ZIP и запуск обеих игр с локальными данными.

## 12 декабря 2026 года. Движение и вторая гибель

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [сравнение очередей и звуков](enemy-audio.md), [кампании](campaign-results.md), check-level-routes для первых уровней, check-walk, check-hands, check-enemy-audio, check-ledges, check-impact-frames и check-gameplay. `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска software/OpenGL/GLES2. Максимальная средняя разница RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил ZIP и запуск обеих игр с локальными данными.

## 12 декабря 2026 года. Столкновения и оставшиеся символы

Собраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены check-world, check-level-routes, check-enemy-audio, check-walk, check-ledges, check-hands, check-gameplay, check-impact-frames и [проверки гибели](enemy-audio.md). 180 отсчётов рук и 20 очередей серий совпали. `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска, максимальное среднее расхождение RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил ZIP и запуск обеих игр с местными данными. Пройдены первые карты, полные [автопрохождения](campaign-results.md) после изменения столкновений не пройдены.

## 12 декабря 2026 года. Контакт у границы клетки и наведение

Сборка `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` прошла. Проверены check-world, check-level-routes, check-walk, check-hands, check-enemy-audio, check-ledges, check-impact-frames и check-death. Сверены 440 отсчётов гибели и активации, по 108 проходов очереди на игру, 180 отсчётов рук и 20 серий. Обновлены [контакты](ledge-fov.md) и [наведение врагов](enemy-audio.md). Команда `py research/experiments/windows-runtime/matrix.py` завершила 123 запуска, худшее среднее отклонение RGB после уменьшения 0,52 и 0,43. Команда `py build/windows/pack.py` проверила ZIP и запуск обеих игр по три кадра с локальными данными. Через SDL до финального меню пройдены все 11 карт Raising Dead и все 10 карт «Смуты» на третьей сложности. На первой и второй сложностях «Смуты» проверены первые 4 и 6 карт соответственно. [Результаты](campaign-results.md).

## 12 декабря 2026 года. Повторный подбор при полном запасе

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [проверки предметов](A16-gameplay.md), check-gameplay, check-death, check-enemy-audio, check-world, check-ledges и check-level-routes. `py research/experiments/windows-runtime/matrix.py` завершил 123 запуска, худшее среднее отклонение RGB после уменьшения 0,52 и 0,43. `py build/windows/pack.py` проверил состав архива, совпадение файлов и пробный запуск обеих игр с местными данными. В автопрохождении через SDL до финального меню пройдены все 11 карт Raising Dead и все 10 карт «Смуты» на третьей сложности. На первой и второй сложностях «Смуты» проверены первые 6 и 7 карт соответственно. [Протокол](campaign-results.md).

## 12 декабря 2026 года. Попадания в низком проходе

Проверка check-walk дополнена [проверкой высоты попадания](A17-effects.md). Сверены две стартовые прогулки и 174 пробы в обеих играх. Для [маршрутов](campaign-results.md) пересобран check-campaign. Архив игры с SHA-256 ac92f042eab7244648641bfe8523b5e868d49a8b21db4f0200ac64a904f29419 актуален.

## 12 декабря 2026 года. Повторные запросы звука

После изменения звука повторены «py research/experiments/windows-runtime/matrix.py» (123 запуска, худшее среднее абсолютное отклонение RGB 0,52 и 0,43), check-campaign по [маршрутам](campaign-results.md) на 6, 7, 10 и 11 карт соответственно и «py build/windows/pack.py». Распакованный архив прошёл запуск обеих игр с внешними данными.

## 12 декабря 2026 года. Подбор предметов на такте игрока

После изменения подбора и порталов `py research/experiments/windows-runtime/matrix.py` проверил 123 запуска. Максимальная средняя абсолютная разница RGB 0,52 и 0,43. [Три полных кампании и одна частичная](campaign-results.md) воспроизведены через SDL. `py build/windows/pack.py` проверил состав архива, распаковку и по три кадра обеих игр с локальными данными.

## 12 декабря 2026 года. Четыре полных прохождения через SDL

[Повторный прогон](campaign-results.md) завершил все 41 варианта карт с возвратом в главное меню. Изменился только тестовый игрок. SHA-256 smutard.exe и архива проверены повторно и остались прежними.

## 12 декабря 2026 года. Попадания и двери

Пересобраны smutard и check-campaign. После [изменения дверей](A16-doors.md) команда `& tools/research/run-campaigns.ps1` повторила [все четыре прохождения](campaign-results.md) без изменения числа команд, итогов и здоровья на выходе. `py build/windows/pack.py` проверил состав и целостность ZIP, запустил по три программных кадра из распакованного EXE с локальными данными. Полная матрица рендеров для этой правки не повторялась.

## 12 декабря 2026 года. Повторные попадания и защита стеной

Пересобраны smutard и check-campaign. [Кампании](campaign-results.md) и [пробы стен](A16-doors.md) прошли. Через build/windows/check-simulation.ps1 запущены check-walk, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death и check-notices. Пройдены серии trace-enemy-order.py --sustained. После упаковки `py build/windows/pack.py` сравнил содержимое и запустил обе игры с локальными данными на три программных кадра. Матрица GL и GLES2 для этой правки не повторялась.

## 12 декабря 2026 года. Выбор цели при горизонтальном взгляде

Пересобраны smutard и check-campaign. Проверены [углы выстрела](A16-gameplay.md), [четыре прохождения](campaign-results.md), check-walk, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death и check-notices через build/windows/check-simulation.ps1. Повторно пройдены trace-impact-position.py --burst, trace-door-input.py, trace-player-contact.py и trace-enemy-order.py --sustained.

`py research/experiments/windows-runtime/matrix.py` завершила все 123 однокадровых запуска. На стартовых видах после уменьшения до 64×48 максимальная средняя абсолютная разница RGB между программным и аппаратными рендерами составила 0,52/255 для «Смуты» и 0,43/255 для RD. Журнал в build/windows/aim-matrix.log. `py build/windows/pack.py` проверил состав архива, распаковал его и запустил обе игры с локальными данными на три программных кадра.

## 12 декабря 2026 года. Вертикальный обзор и наведение

Пересобраны smutard и check-campaign. Пройдены [кампании](campaign-results.md), check-walk, check-contact, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death, check-notices, check-portal-input и check-level-routes через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил состав и запуск распакованного EXE по три программных кадра на локальных данных обеих игр с драйверами dummy. Физический геймпад и полная матрица рендеров в этом прогоне не проверялись.

## 12 декабря 2026 года. Пробуждение и поворот неподвижных врагов

Пересобраны smutard и check-campaign. Пройдены [кампании](campaign-results.md), check-level-routes, check-contact, check-walk, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death и check-notices через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил ZIP и запуск обеих игр по три кадра на локальных данных с драйверами dummy. Физический ввод и матрица рендеров повторно не проверялись.

## 12 декабря 2026 года. Преследование и реакция на попадание

Пересобраны smutard и check-campaign. Пройдены [кампании](campaign-results.md), check-level-routes, check-contact, check-walk, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death и check-notices через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил ZIP и запуск обеих игр по три кадра на локальных данных с драйверами dummy. Физический ввод и матрица рендеров повторно не проверялись.

## 12 декабря 2026 года. Враги и два таймера двери

Пересобраны smutard и check-campaign. Пройдены [кампании](campaign-results.md), check-level-routes, check-contact, check-walk, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death и check-notices через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил ZIP и запуск обеих игр по три кадра на локальных данных с драйверами dummy. Физический ввод и матрица рендеров повторно не проверялись.

## 12 декабря 2026 года. Нажимные плиты и группы врагов

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Прошли [кампании](campaign-results.md), check-walk, check-door-angles, check-gameplay, check-ledges, check-enemy-audio, check-world, check-hands, check-death, check-notices и check-portal-input через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил запуск обеих игр из архива на локальных данных по три программных кадра с драйверами dummy. Физический геймпад и аппаратная графика повторно не проверялись.

## 12 декабря 2026 года. Выход с уровня и звук площадки

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [кампании](campaign-results.md), check-gameplay, check-ledges, check-results, check-voice, check-walk, check-door-angles, check-enemy-audio, check-world, check-hands, check-death и check-notices через build/windows/check-simulation.ps1 прошли. `py build/windows/pack.py` проверил запуск из архива по три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства и аппаратный вывод повторно не проверялись.

## 12 декабря 2026 года. Последний кадр попадания и остановка звука

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Прошли [кампании](campaign-results.md), check-impact-clock, check-voice, check-gameplay, check-ledges, check-results, check-walk, check-door-angles, check-enemy-audio, check-world, check-hands, check-death и check-notices через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил запуск из архива по три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства и аппаратный вывод повторно не проверялись.

## 12 декабря 2026 года. Проекция эффектов и горизонт

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. После изменения горизонта и глубины эффектов `py research/experiments/windows-runtime/matrix.py` выполнил 123 запуска на всех картах, максимальная средняя разница каналов стартовых кадров с программным выводом 0,52 в «Смуте», 0,43 в RD после уменьшения до 64×48. После последней поправки UV проверены отдельно [72 кадра эффектов](A17-effects.md), [кампании](campaign-results.md), check-impact-clock, check-gameplay, check-ledges, check-results, check-walk, check-hands и check-notices через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил запуск из архива по три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства ввода повторно не проверялись.

## 12 декабря 2026 года. Размеры и освещение противников

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. `py research/experiments/windows-runtime/matrix.py` выполнил 123 запуска на всех картах, максимальная средняя разница каналов стартовых кадров с программным выводом 0,49 в «Смуте», 0,43 в RD после уменьшения до 64×48. Проверены [180 снимков](A18-light.md), [кампании](campaign-results.md), check-impact-frames, check-gameplay, check-results, check-walk, check-hands и check-notices через build/windows/check-simulation.ps1. `py build/windows/pack.py` проверил запуск из архива по три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства ввода повторно не проверялись.

## 12 декабря 2026 года. Полупрозрачные спрайты

Сборка `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [прохождения](campaign-results.md), [234 снимка](A18-light.md), check-impact-frames, check-gameplay, check-results, check-walk, check-hands и check-notices. `py research/experiments/windows-runtime/matrix.py` выполнил 123 запуска на 41 варианте карт в software, OpenGL и GLES2. Максимальная средняя разница каналов стартовых кадров после уменьшения 0,49 в «Смуте» и 0,43 в RD. `py build/windows/pack.py` проверил из архива три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства ввода и ARM в этом прогоне не проверялись.

## 12 декабря 2026 года. Растеризация спрайтов

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [прогоны кампаний](campaign-results.md), [проверки растеризации](A18-light.md), check-impact-frames, check-gameplay, check-results, check-walk, check-hands и check-notices прошли. `py research/experiments/windows-runtime/matrix.py` выполнил 123 запуска на 41 варианте карт в software, OpenGL и GLES2. Максимальная средняя разница каналов стартовых кадров после уменьшения 0,43 в «Смуте» и 0,06 в RD. `py build/windows/pack.py` проверил из архива три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства ввода и ARM в этом прогоне не проверялись.

## 12 декабря 2026 года. Ракурс врага при повороте и смене состояния

Сборка `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [сравнение ракурсов](A17-effects.md), check-gameplay, check-death, check-walk, check-enemy-audio, check-actor-render, check-results, check-impact-frames, check-level-routes и [кампании](campaign-results.md). `py build/windows/pack.py` проверил из архива три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Повторный обход врага и размеры спрайта

Сборка `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены [сравнение позиций и размеров](A17-effects.md), [кампании](campaign-results.md) и 123 запуска `py research/experiments/windows-runtime/matrix.py` на 41 варианте карт. Максимальная средняя разница каналов стартовых кадров после уменьшения 0,43 для «Смуты» и 0,06 для RD между программным выводом и профилями OpenGL. `py build/windows/pack.py` проверил из архива три программных кадра каждой игры с локальными данными и драйверами dummy. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Разворот камеры и последний кадр гибели

Сборка `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`, максимальная средняя абсолютная ошибка RGB между стартовыми видами 0,43 для «Смуты» и 0,06 для RD. Desktop GL и GLES2 используют общий src/opengl.cpp. `py build/windows/pack.py` проверил по три программных кадра из архива с локальными данными игр. ARM и физические устройства ввода не проверялись.

## 12 декабря 2026 года. Очередь предметов и эффектов

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и `py research/experiments/windows-runtime/matrix.py` прошли. На 123 запусках максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров составила 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Заполнение таблицы эффектов

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Таймеры при повторной активации

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. После добавления метода чтения числа таймеров для стенда выполнены повторная сборка и `py build/windows/pack.py`. Проверено три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Гибель в дверном проёме

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Общий аппаратный рендер и выбор профиля

Сборка `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. [Переключение из меню](in-game-settings.md) проверено в Windows. `py research/experiments/windows-runtime/matrix.py` прошёл 123 запуска с явным выбором, максимальная средняя абсолютная ошибка RGB 0,43 для «Смуты» и 0,06 для RD. `tools/research/run-campaigns.ps1` довёл четыре кампании до меню, журнал 42bb1dd69f7a4a0c96ac427b1d15db36 в build/windows/campaign-runs. `py build/windows/pack.py` проверил архив с локальными данными. Linux и ARM не проверялись.

## 12 декабря 2026 года. Граница занятости дверного проёма

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Перенос на занятую клетку

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Шаг на входе в портал

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Спуск и просвет на границе клеток

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Вода и выход на берег

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Радиус столкновения игрока

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Опора у угла уступа

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Остановка врага на спуске

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Предметы после гибели над водой

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Проход через клетки предметов

Пересобраны smutard и check-campaign командой `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Максимальная средняя абсолютная ошибка RGB между стартовыми видами программного и аппаратного рендеров 0,43 для «Смуты» и 0,06 для RD. `py build/windows/pack.py` проверил три программных кадра каждой игры из архива с локальными данными. Физические устройства ввода и ARM не проверялись.

## 12 декабря 2026 года. Попадание по бочке

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и `build/windows/check-simulation.ps1 check-gl-profiles` прошли. Проверены меню, смена разрешения, автоматический переход между профилями и принудительный выбор. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Контакт с предметом

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 11 стендов check-simulation прошли. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Подбор во время атаки

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 11 стендов check-simulation прошли. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Повторная смена слота

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 11 стендов check-simulation прошли. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Возврат к ходьбе после атаки

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 11 стендов check-simulation прошли. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Ранение и повторный вызов во время атаки

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 11 стендов check-simulation прошли. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Гибель во время атаки и повторный вызов

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 12 стендов check-simulation прошли. На check-hands дополнительно проверены trace-hands.py --repeat и --pickup, 26 208 и 4320 тактов без расхождений. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Течение и звук при погружении

`cmake --build build/windows/cmake --target smutard check-campaign --parallel 8` и 12 стендов check-simulation прошли. Повторены 1050 тактов разлёта на check-radial. Пройдены 123 запуска `py research/experiments/windows-runtime/matrix.py`. Архив проверен через `py build/windows/pack.py`. Физические устройства ввода и Linux ARM не проверялись.

## 12 декабря 2026 года. Непрерывный спуск в поток

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, check-gl-profiles, 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Профили GL проверены на Windows, ARM не проверялся.

## 12 декабря 2026 года. Разгон и шаг падения

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Инерция и клетка триггера

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, check-gl-profiles, [кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Столкновение при активации плиты

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, check-gl-profiles, [кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Порядок вызова плиты и попадания

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, check-gl-profiles, [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Завершение эффекта перед ходом игрока

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, check-gl-profiles, [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Выбор двери и порядок обработки попадания

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, check-gl-profiles, [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Дверь и окончание эффекта попадания

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Ключ на месте последней панели

Прошли `cmake --build build/windows/cmake --target smutard check-campaign --parallel 8`, [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Повторный выстрел и проверка настроек

Прошли `cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 8`, [проверка меню](A23-front.md), [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Мышь в списке клавиш при 320×240

Прошли `cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 8`, [проверка меню](A23-front.md), [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Каналы эффектов и цикл двери в «Смуте»

Прошли `cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 8`, [проверка меню](A23-front.md), [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Раздельные голоса врагов

Прошли `cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 8`, [проверка меню](A23-front.md), [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Одновременные звуки попаданий

Прошли `cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 8`, [проверка меню](A23-front.md), [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Очередь звуков при открытии двери

Прошли `cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 8`, [проверка меню](A23-front.md), [четыре кампании](campaign-results.md), 123 запуска `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Физический геймпад, Linux и ARM в этой серии не проверялись.

## 12 декабря 2026 года. Строки пола и столбцы стен

Сборка CMake smutard, check-campaign, check-menu, затем `tools/research/run-menu.ps1`, `tools/research/run-campaigns.ps1` (4e8028547df846fd97b0d2cae485e7d3), `py research/experiments/windows-runtime/matrix.py`. Пройдены меню, четыре кампании до финального меню и 123 запуска. Максимальная средняя абсолютная разница RGB между уменьшенными изображениями разных рендеров 6,20 и 6,62. [Сравнение с оригиналами](A04.md) проведено отдельно. Архив собран через `py build/windows/pack.py`.

## 12 декабря 2026 года. Отрисовка движущейся двери и перекрытие противника

После [изменения дверей](A16-doors.md) пересобраны smutard, check-campaign и check-menu. Прошли run-menu.ps1, run-campaigns.ps1 (5a8f22f21c9d4120aab8c7d751361990, четыре финала) и 123 запуска через research/experiments/windows-runtime/matrix.py. Упаковка через build/windows/pack.py.

## 12 декабря 2026 года. Одновременный подбор, смена слота и удержание огня

Сборка CMake smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md), py research/experiments/windows-runtime/matrix.py. Успешны 123 запуска, максимальная средняя абсолютная разница RGB на уменьшенных кадрах 6,20 / 6,62. Повторён [бой у двери](A16-doors.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Анимация рук при гибели и возврат на старт

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [бой у двери](A16-doors.md) и [гибель игрока](player-death.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Занятая клетка при возрождении

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [проверки плит](floor-triggers.md) и [гибель игрока](player-death.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Пересечение игрока и движущегося врага

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [проверки плит](floor-triggers.md) и [гибель игрока](player-death.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Попадание в клетку гибнущего врага

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [проверки плит](floor-triggers.md) и [гибель игрока](player-death.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Контакт с предметом при нулевом здоровье

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [проверки плит](floor-triggers.md) и [гибель игрока](player-death.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Лечение после начала падения

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [проверки плит](floor-triggers.md) и [гибель игрока](player-death.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Размеры стен на перепадах высот

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [сравнения кадров боя](A18-light.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Стыки граней в аппаратном рендере

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Повторены [проверки перекрытия и кадров огня](A18-light.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Микшер первого боя «Смуты»

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки микшера и голосов](A20-audio.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Повтор звука площадки выхода

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки звука площадки выхода](A20-audio.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Голоса врагов и одновременные атаки в Raising Dead

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки одновременных голосов](A20-audio.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Выбор цели при гибели ближнего врага

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки выбора цели](vertical-aim.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Последний кадр при повороте камеры

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки 264 снимков](A17-effects.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Ввод и повторная активация после загрузки уровня

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Подбор на плите и гибель в телепорте

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Гибель и атаки на выходе из телепорта

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Первый бой через SDL2 и короткое нажатие курка

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Поворот при ходьбе и угол первого попадания

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Первое попадание и масштабирование интерфейса

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Вид двери под углом

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Уклонение и длительность вспышки урона

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Три попадания за один такт

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Стены у уступов, плит и выходов

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Максимальная ошибка RGB на уменьшенных стартовых кадрах 0,66 для «Смуты» и 0,78 для RD. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Пол и перекрытие спрайтов на спусках

Сборки smutard, check-campaign и check-menu, tools/research/run-menu.ps1, [четыре кампании](campaign-results.md) и 123 запуска через py research/experiments/windows-runtime/matrix.py. Максимальная ошибка RGB на уменьшенных стартовых кадрах 0,01 для «Смуты» и 0,05 для RD. Пройдены [проверки перезапуска](A12-input.md). Архив проверен через py build/windows/pack.py с распаковкой и запуском обеих игр.

## 12 декабря 2026 года. Звук в меню паузы

После [остановки эффектов в паузе](A20-audio.md) повторены [меню и кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` прошёл 123 запуска. Наибольшее среднее абсолютное отклонение RGB на уменьшенных кадрах 0,01 для «Смуты» и 0,05 для RD. Обновлены [руководство](../windows.md) и архив через py build/windows/pack.py с проверкой распаковки и запуска.

## 12 декабря 2026 года. Смена разрешения перед закрытой дверью

После [исправления смены разрешения](A16-doors.md) повторены [меню и кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` прошёл 123 запуска. Наибольшее среднее абсолютное отклонение RGB на уменьшенных кадрах 0,01 для «Смуты» и 0,05 для RD. Обновлён архив через py build/windows/pack.py с проверкой распаковки и запуска.

## 12 декабря 2026 года. Общий край двух полотен

После [исправления стыка дверей](A16-doors.md) повторены [меню и кампании](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` прошёл 123 запуска. Наибольшее среднее абсолютное отклонение RGB на уменьшенных кадрах 0,01 для «Смуты» и 0,05 для RD. Обновлён архив через py build/windows/pack.py с проверкой распаковки и запуска.

## 12 декабря 2026 года. Выбор из пустого слота

После [исправления ручного выбора](A16-gameplay.md) прошли [тесты управления и кампаний](campaign-results.md). `py research/experiments/windows-runtime/matrix.py` прошёл 123 запуска с наибольшим средним отклонением RGB 0,01 у «Смуты» и 0,05 у RD. Архив пересобран через `py build/windows/pack.py`. Распакованный EXE проверен на обеих локальных установках, игровые данные в архив не включены.

## 12 декабря 2026 года. Течение во время гибели и возрождения

После [исправления анимации воды](floor-triggers.md) выполнены `cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8`, `& tools/research/run-menu.ps1`, `& tools/research/run-restart.ps1`, `py research/experiments/windows-runtime/matrix.py` и `py build/windows/pack.py`. Успешны 111 событий меню, 18 путей перезапуска, 384 такта плит и 123 запуска на всех картах с тремя графическими режимами. Наибольшее среднее отклонение RGB при сравнении уменьшенных начальных кадров 0,01 у «Смуты» и 0,05 у RD. Архив распакован и проверен с данными обеих игр.

## 12 декабря 2026 года. Номер попытки при входе и возрождении

Для [экрана попытки](A23-front.md) выполнены `cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8`, `& tools/research/run-menu.ps1`, `& tools/research/run-restart.ps1`. Прошли 123 события меню, 18 путей перезапуска, проверены снимки в build/windows/menu-runs/f86ca407639d4fa2bdde4e6c0f552fc9/menu-qa. До снятия тени с текста также прошли `& build/windows/check-simulation.ps1 check-results` (24 перехода) и `py research/experiments/windows-runtime/matrix.py` (123 прямых запуска без заставки). `py build/windows/pack.py` проверил распаковку и запуск обеих игр.

## 12 декабря 2026 года. Попадание на последнем такте уровня

После [исправления последней вспышки](A17-effects.md) выполнены `cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8`, `& tools/research/run-menu.ps1`, [кампании и тесты переходов](campaign-results.md), `& tools/research/run-restart.ps1` и `py build/windows/pack.py`. Проверены 123 события меню, 18 путей перезапуска, 384 такта плит и распакованная сборка с данными обеих игр.

## 12 декабря 2026 года. Течение и выход после гибели персонажа

После [исправления контакта с водой](floor-triggers.md) выполнены `cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8`, run-menu.ps1, run-campaigns.ps1, run-restart.ps1 из tools/research и `py build/windows/pack.py`. Проверены 123 события меню, 18 путей перезапуска и четыре кампании с 41 результатом в build/windows/campaign-runs/fe904bb08b5847808cedc2b5e6d90198. Распакованный EXE запущен с данными обеих игр.

## 12 декабря 2026 года. Смертельный удар на шаге к порталу

После [исправления входа в портал](floor-triggers.md) выполнены `cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8`, run-menu.ps1, run-campaigns.ps1, run-restart.ps1 и check-results для software, opengl и gles2. Пройдены 123 события меню, 18 путей перезапуска, 72 сценария выхода и четыре кампании с 41 результатом. Журналы в build/windows/campaign-runs/77882b05d4584231bb22944d4cebe7f1. Архив проверен через `py build/windows/pack.py`.

## 12 декабря 2026 года. Пять тактов перед показом номера попытки

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8 прошла. tools/research/run-menu.ps1 прошёл 123 события, восстановление настроек, указатель и колесо в обеих играх, 12 проверок обзора с дверями и 6 падений. tools/research/run-restart.ps1 прошёл 18 маршрутов, 384 такта плит, 12 первых и 2 продолженных попадания без оставшегося ввода. Архив обновлён через py build/windows/pack.py. Физические устройства и другие платформы не проверялись.

## 12 декабря 2026 года. Отсчёт после подтверждения попытки

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8 успешна. tools/research/run-menu.ps1 и tools/research/run-restart.ps1 прошли, включая [проверку записи SDL](enemy-audio.md), 123 события меню, 12 проверок обзора, 6 падений и 18 маршрутов перезапуска. После добавления проверки поз повторены сборка check-menu, --voices и 123 события. Архив пересобран через py build/windows/pack.py. Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Движение с первого такта после подтверждения попытки

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart check-fight-input --parallel 8 выполнена в два вызова. build/windows/check-fight-input.exe build/windows/smuta build/windows/rd прошёл проверки ввода и боя. В tools/research/run-menu.ps1 включены шесть прогонов [первого боя](A23-front.md). Пройдены проверки меню, записи SDL, 12 сценариев обзора и 6 падений. tools/research/run-restart.ps1 прошёл 18 маршрутов и 384 такта плит без остаточного ввода. Архив обновлён через py build/windows/pack.py. Проверки выполнены на Windows x64.

## 12 декабря 2026 года. Жизни на новой карте и статистика после поражения

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8 успешна. Пройдены tools/research/run-campaigns.ps1, build/windows/check-simulation.ps1 check-death и py tools/research/trace-death.py, build/windows/check-simulation.ps1 check-results и дополнительные запуски check-results с opengl, gles2 и отдельной папкой для записей. Проверены [переходы](campaign-results.md) и check-menu --loss, включённый в tools/research/run-menu.ps1. После обновления маршрута 3 tools/research/run-restart.ps1 прошёл 18 сценариев и 384 такта плит. Обновлены [руководство](../windows.md) и архив через py build/windows/pack.py. Физический геймпад, Linux и ARM в этом прогоне не проверялись.

## 12 декабря 2026 года. Попытка с нулевым здоровьем и голос при падении

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-fight-input check-menu check-restart --parallel 8 прошла. Выполнены tools/research/run-menu.ps1 и tools/research/run-restart.ps1, включая [12 сценариев потери жизней](campaign-results.md) и 18 маршрутов перезапуска. Через build/windows/check-simulation.ps1 собраны и запущены check-death, check-results, check-portal-death и check-reset-audio. Выполнены py tools/research/trace-death.py и py tools/research/trace-portal.py build/windows/check-portal-death.exe --lethal. [Результаты звука](A20-audio.md), [руководство](../windows.md). Архив обновлён через py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Спуск под низкий потолок и подъём в начале шага

Выполнены cmake --build build/windows/cmake --target smutard check-campaign --parallel 8, check-ledges, check-ledge-input, [сравнение перемещений](ledge-fov.md), [прохождения](campaign-results.md) и py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Дистанция пробуждения и ближней атаки

Сборка cmake --build build/windows/cmake --target smutard check-campaign --parallel 8. Через build/windows/check-simulation.ps1 выполнены check-enemy-audio, check-visible-cells и check-fight-audio с SMUTARD_ENTRY_AUDIO=1. Выполнены py tools/research/trace-visible-cells.py build/windows/check-visible-cells.exe build/windows/smuta build/windows/rd, py tools/research/trace-smuta-mixer.py --entry, [проверка атак](enemy-audio.md) и [кампаний](campaign-results.md). Архив обновлён через py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Видимость игрока на границе дверного проёма

Сборка cmake --build build/windows/cmake --target smutard check-campaign --parallel 8. Через build/windows/check-simulation.ps1 выполнены check-contact, check-enemy-audio, check-walk, check-door-fight и check-visible-cells. [Видимость](A16-gameplay.md), [звуки](enemy-audio.md), [кампании](campaign-results.md). Архив обновлён через py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Проход через дверь и плита вызова в одном проёме

Сборка cmake --build build/windows/cmake --target smutard check-campaign --parallel 8. Через build/windows/check-simulation.ps1 выполнены check-door-plate, check-world, check-door-fight и check-radial. Выполнены py tools/research/check-door-fight.py и py tools/research/trace-impact-position.py --door-step. [Проверка движения](A16-doors.md), [кампании](campaign-results.md). Архив обновлён через py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Движение игрока и смена клетки врага внутри такта

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-fight-input --parallel 8. Через build/windows/check-simulation.ps1 выполнены check-actor-crossing, check-door-plate, check-contact, check-ledge-input и check-radial. [Враги](enemy-audio.md), [двери](A16-doors.md), [кампании](campaign-results.md). py tools/research/trace-contact.py build/windows/check-contact.exe --drop дал по 25 392 совпадения. Выполнены build/windows/check-fight-input.exe build/windows/smuta build/windows/rd --capture N для N от 0 до 2 и py tools/research/compare-first-impact.py. В каждом профиле проверены 70 сценариев и три проверки управления. Первая вспомогательная команда ожидала устаревшие 72 строки вывода, поэтому после проверки явного состава 73 строк заново выполнены все три захвата. Совпали проверяемые пиксели эффектов и врагов на 327 снимках «Смуты» и 162 RD. Архив обновлён через py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Начальная высота камеры при загрузке и возрождении

Сборка cmake --build build/windows/cmake --target smutard check-campaign check-menu check-fight-input --parallel 8. Выполнены tools/research/run-menu.ps1, [кампании](campaign-results.md), [падение](player-death.md) и [аудио](A20-audio.md). Через build/windows/check-simulation.ps1 собраны check-death, check-portal-death, check-portal-cells, check-portal-input, check-first-fight, check-visible-cells и звуковые стенды. Повторены py tools/research/trace-portal.py, py tools/research/trace-visible-cells.py build/windows/check-visible-cells.exe build/windows/smuta build/windows/rd. Захват check-fight-input --capture 0, 1, 2 и py tools/research/compare-first-impact.py подтвердили совпадение проверяемых пикселей на 489 снимках. В py research/experiments/windows-runtime/matrix.py прошли 123 запуска. На уменьшенных кадрах 64×48 максимальная средняя абсолютная разница RGB между программным и аппаратным выводом 0,01 для «Смуты» и 0,05 для RD. Архив обновлён через py build/windows/pack.py. Физический геймпад, Linux и ARM на этом шаге не проверялись.

## 12 декабря 2026 года. Управление после возрождения и паузы

Сборка включает [изменения ввода при возрождении и снятии паузы](A12-input.md). Проверены [меню](A23-front.md), check-fight-input с --capture 0, 1, 2 и compare-first-impact.py. В 327 кадрах «Смуты» и 162 кадрах Raising Dead совпали проверяемые пиксели попаданий и объектов. Архив обновлён через py build/windows/pack.py.

## 12 декабря 2026 года. Счётчики и сообщение во время боя в «Смуте»

Обновлены [игровой интерфейс](A23-front.md) и [сообщения](A25-notices.md). Сборка cmake --build build/windows/cmake --target smutard check-campaign check-menu check-fight-input --parallel 8. Архив обновлён через py build/windows/pack.py. Состояние и оставшиеся работы сведены в [README](../../README.md).

## 12 декабря 2026 года. Первый бой и переключение геймпадов

Сборка cmake --build build/windows/cmake --target check-fight-input smutard check-menu check-restart check-campaign --parallel 8. Выполнены build/windows/check-fight-input.exe build/windows/smuta build/windows/rd и [проверки ввода](A12-input.md). Пересобран пакет через py build/windows/pack.py с обновлённым [руководством](../windows.md).

## 12 декабря 2026 года. Архив Windows и выбор установленной игры

Сборка cmake --build build/windows/cmake --target smutard check-menu check-restart check-campaign --parallel 8 и упаковка py build/windows/pack.py. Запуск из ZIP проверен командой py tools/research/check-windows-package.py. [Результаты и границы проверки](A32-package.md).

## 12 декабря 2026 года. Полные кампании с отрисовкой каждого кадра

В [A29](A29-performance.md) ускорены масштабирование интерфейса в software и преобразование текстур в OpenGL и GLES2. Выполнены cmake --build build/windows/cmake --target smutard check-campaign check-menu check-restart --parallel 8, py build/windows/pack.py, py tools/research/check-windows-package.py, tools/research/run-menu.ps1 и tools/research/run-restart.ps1. Пройдены 123 события меню, 18 путей перезапуска, 384 такта плит и 6 падений. В py research/experiments/windows-runtime/matrix.py проверены 123 старта, сравнение уменьшенных снимков 64×48 с software дало наибольшую среднюю ошибку RGB 0,01 у «Смуты» и 0,05 у Raising Dead.

## 12 декабря 2026 года. Смена рендера и языка на паузе

Сборка cmake --build build/windows/cmake --target smutard check-menu check-restart check-campaign --parallel 8. Упаковка py build/windows/pack.py, [проверка ZIP](A32-package.md), [проверка смены видеорежима](A29-performance.md). Повторены tools/research/run-menu.ps1 и tools/research/run-restart.ps1, включая 123 события меню, 12 проверок дверей, 6 падений и 18 сценариев перезапуска.

## 12 декабря 2026 года. Каталог сообщений и вычитка переводов

Сборка cmake --build build/windows/cmake --target smutard check-menu check-restart check-campaign --parallel 8. Упаковка py build/windows/pack.py, [проверка ZIP](A32-package.md), [проверка каталога](A24-localization.md). Повторены tools/research/run-menu.ps1 и tools/research/run-restart.ps1, включая 123 события меню, 12 проверок дверей, 6 падений и 18 сценариев перезапуска.

## 12 декабря 2026 года. Карта в обеих играх

Новая сборка содержит [карту обеих игр](automap.md), общий файл привязок включает automap и pad_map. [Проверка комплекта](A32-package.md).

## 13 декабря 2026 года. Вывод программного кадра Windows

При смене меню на уровень создавался новый ускоренный вывод SDL для того же окна. По сообщению пользователя в полноэкранной «Смуте» оставалось меню при работающем звуке. В изолированной среде на прежнем EXE эффект не воспроизведён. На Windows программный рендер возвращён на SDL_GetWindowSurface и SDL_UpdateWindowSurface, отключено ускорение поверхности, после её обновления вызывается DwmFlush из системной библиотеки. Вне Windows сохранён прежний путь. В check-walk-render подтверждены оба режима синхронизации. py tools/research/check-windows-package.py --fullscreen-start проверяет снимки клиентской области через PrintWindow и выборку 80×60 точек при смене экранов. Проверены обе поставки, разрешение рендера 960×720 на рабочем столе 2560×1440. Это не измерение физического вывода монитора.

## 13 декабря 2026 года. Переходы между рендерами

py tools/research/check-windows-package.py --fullscreen-switch на отдельном рабочем столе. Два перехода туда и обратно из меню, ещё один из паузы. Проверены смена HWND, запись рендера, активное окно и фокус Win32. Содержимое клиентской области через PrintWindow проверяется только на программном пути. Проверяются сложность, попытка, игра, пауза, продолжение и карта по Tab с возвратом в игру. На неактивном рабочем столе SDL не получил фокус клавиатуры даже при активном окне Win32. Удержание W проверяется отдельно через [стенд SDL](A33-windows-acceptance.md).

## 13 декабря 2026 года. Повтор после исправления 7-1

Команды cmake --build build/windows/cmake --target smutard check-campaign check-menu --parallel 6, tools/research/run-menu.ps1 и повтор с -Descent, -Automap и -EncounterAudio. Прошли 99 событий, настройки, мышь, пауза, спуск и карта на трёх профилях. Совпали все отсчёты записей первого боя, 307200 стереокадров «Смуты» и 263168 RD. См. [поставку](A32-package.md).
