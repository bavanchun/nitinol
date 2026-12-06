#!/bin/sh
set -eu

cd "$(dirname "$0")/.."
if grep -RinE --include='*.c' --include='*.cpp' --include='*.h' --include='*.hpp' --include='*.in' \
    'noctalia[.]dev' src lib; then
  exit 1
else
  test "$?" -eq 1
fi
