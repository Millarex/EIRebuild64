# Документация EIRebuild64

Начни с [локальной сборки](../BUILD.md), если поднимаешь окружение, или с [карты кода](architecture/overview.md), если
ищешь реализацию механики. Рабочие документы описывают форк. В [архиве](archive/README.md) сохранены материалы исходного
проекта с их первоначальными допущениями.

## Эксперименты

[Журнал экспериментов](experiments/README.md) — результаты сравнений, принятые настройки и открытые вопросы.
Причины просадки при вращении камеры найдены, [правки отложены](specs/003-camera-rotation.md#что-показал-замер-23122026). Развёртка фильтра теней отложена, ускорение ландшафта включено.

## Разработка

- [К чему мы идём](architecture/direction.md): ядро, данные, моды, редактор и симулятор боёв
- [Общие правила](../AGENTS.md) · [План](specs/roadmap.md) · [Возможные фичи](specs/ideas.md) · [Очередь задач](specs/README.md) · [Исследования](research/README.md)

- [Собрать, поставить в игру и запустить одной командой](testing/test-game.md)
- [Где лежат проверки и как их запускать](../tests/README.md)
- [Прохождение первого акта: что посмотреть](testing/act-1.md)
- [Общие места: где искать, если сломалось](testing/shared-changes.md)
- [Модульные тесты: запуск и как добавить](testing/unit-tests.md)
- [Тесты перед рефакторингом](testing/strategy.md)
- [Диагностика кадра](testing/strategy.md#диагностика-кадра) и [проверки кэшей](testing/strategy.md#проверка-корректности-кэша)
- [refresh_map_data: новые числа врагов в старом сохранении](testing/refresh-map-data.md)
- [Захват F11 и сравнение кадров](testing/f11-capture.md)
- [Проверка кода через clang на Mac](testing/clang-check.md)
- [Системные требования и методика измерений](build/system-requirements.md)

| Задача                             | Документ                                                             |
|------------------------------------|----------------------------------------------------------------------|
| Проверить окружение и получить EXE | [Сборка Release x64](../BUILD.md)                                    |
| Подготовить SDK и библиотеки       | [Зависимости](build/dependencies.md) · [Лицензии](../THIRD_PARTY.md) |
| Найти код подсистемы               | [Карта кода](architecture/overview.md)                               |
| Ускорить бой и кадр                | [Игровые циклы и цена боя](architecture/game-loops.md)               |
| Найти расхождение мира и картинки  | [Обмен клиента и сервера](architecture/client-server.md)             |
| Поменять данные или баланс         | [Данные игры](architecture/game-data.md)                             |
| Спланировать изменение структуры   | [План рефакторинга](architecture/refactoring.md)                     |
| Описать изменение                  | [Правила разработки и документации](../CONTRIBUTING.md)              |

## Игровые системы

- [Данные игры: где что лежит и как менять](architecture/game-data.md), план принят, враги, материалы и оружие уже собираются из `Assets/`
- [Где правила баланса живут сейчас](engine/balance-config.md)
- [AssetToolbox: сборщик JSON, генератор врагов, просмотр карт и архивов мода](../tools/AssetToolbox/docs/README.md)
- [Все инструменты репозитория](../tools/README.md)

- [Владение предметами и индексы менеджера](engine/owner-membership.md)
- [Геймпад и XInput](engine/GAMEPAD.md)
- [Звук, музыка и паузы](engine/audio.md)
- [Сохранения: формат, совместимость, свои механики](engine/saves.md)
- [Карта экранов интерфейса](engine/ui-screens.md)
- [Как наполнять игровой справочник](assets/wiki.md)
- [Подготовка кадра на процессоре: карта кода и замеры](engine/scene-prep.md)
- [Экран загрузки](engine/loading-screen.md)
- [Журнал боя: как читать строку, значки, примеры](engine/combat-log.md)
- [Как бойцы ходят и встают вокруг цели](engine/crowd.md)
- [Анимация старых моделей и плавная смена движений](engine/animation.md)
- [Журнал навигации: почему боец не пошёл](engine/navigation-journal.md)
- [Незаконченные механики: приручение, Charm](engine/unfinished-mechanics.md)
- [Физика осколков на GPU](engine/physics-fx.md)
- [Поиск пути, бюджет и повторные запросы](engine/navigation-queries.md)
- [Длинный маршрут в Развалинах, столкновения и ближний бой](research/navigation-and-collisions.md)
- [Стоимость решений врагов и план замеров](research/enemy-decisions-cost.md)
- [Физический удар, слои брони и HP](engine/physical-damage.md)
- [Как думают враги: зрение, тревога, выбор цели](engine/enemy-ai.md)
- [Магия: урон, мана, чтение, руны, все заклинания](engine/magic.md)
- [Рудные жилы: список, сбор, смена вида](engine/mineral-veins.md)
- [Норма добычи с врагов и монеты](engine/loot-norm.md)
- [Баланс первого акта: принятые числа](engine/act-1-balance.md)
- [Скрипты карт первого акта: задания и сцены](research/act1-scripts/README.md)
- [Старая x86-версия как справочник: движение, отрисовка, где искать](x86-reference/README.md)

## Рендеринг

- [Астральный ландшафт](rendering/astral-terrain.md) и [завесы разломов](rendering/astral-rift-gpu.md)
- [Следы на поверхности](rendering/terrain-prints.md)
- [Освещение предпросмотра в интерфейсе](rendering/preview-studio-lighting.md)
- [Разметка буферов трассировки лучей](rendering/rt-layout-contract.md)
- [Кадр миссии, эффекты и тени](rendering/mission-frame.md)
- [Кэши текстур и композиция портрета](rendering/texture-lifetimes.md)

## Ресурсы и форматы

- [Модели glTF: что уже есть и как работает](assets/gltf-models.md)
- [Экспорт из Blender](assets/character-export.md) и [профиль human.v1](assets/character-profile.md)
- [Экипировка glTF](assets/gltf-equipment.md) и [материалы](assets/gltf-equipment-materials.md)
- [Вторичная анимация Налы](assets/nala-secondary-physics.md)
- [Статические объекты окружения GLB](assets/static-environment-glb.md)
- [Архивы PAK](formats/pak-format.md) · [модели SKN](formats/skn-format.md) · [анимации SKM](formats/skm-format.md)

Унаследованные технические описания сохранены на языке оригинала. Их наличие не означает, что все сценарии уже проверены
на локальной сборке.
