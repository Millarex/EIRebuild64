#!/bin/sh
# Модульные тесты на Mac или Linux. Описание: docs/testing/unit-tests.md. На Windows запускай test-unit.cmd.
set -e
cd "$(dirname "$0")/.."
command -v clang++ >/dev/null || { echo "ОШИБКА: нет clang++. На Mac поставь инструменты: xcode-select --install"; exit 1; }
if ! make -s -C tests/unit -j "$(getconf _NPROCESSORS_ONLN)"; then
    echo "ОШИБКА: тесты не собрались, причина выше."
    exit 1
fi
exec out/unit-tests/unit-tests "$@"
