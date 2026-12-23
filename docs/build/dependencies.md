# Входы локальной сборки

Что поставить на новый компьютер, что лежит в `deps`, каких версий и откуда это взять, описано в
[BUILD.md](../../BUILD.md#новый-компьютер). Точный состав файлов проверяет [prepare-worktree.ps1](../../tools/prepare-worktree.ps1).
Исходники и лицензии перечислены в [THIRD_PARTY.md](../../THIRD_PARTY.md).

Для пересборки PhysX используются CUDA 13.5.0, CMake 4.5.0 и Ninja 1.13.2 из [описания SDK](../../tools/physx/sdk-lock.json). NVCC должен сохранить среду MSVC 14.44 через
--use-local-env. [Рецепт FFmpeg](../../tools/ffmpeg/README.md) описывает подготовку видеобиблиотек. LuaJIT, DirectXTex, DirectXTK и Recast входят в дерево исходников.

Какие зависимости старые и что решено с ними делать: [старые зависимости](../research/old-dependencies.md).

Для анализа в CLion выбери локально сгенерированный compile_commands.json и выполни **Load Compilation Database Project**. Локальные абсолютные пути в этой базе зависят
от машины. Для сборки используй [команду проекта](../../BUILD.md).

Диагностическая утилита [resolve-pdb.cpp](../../tools/resolve-pdb.cpp) пока привязана к DLL DIA SDK от VS 2022 Build Tools. Она не входит в локальную сборку движка.
