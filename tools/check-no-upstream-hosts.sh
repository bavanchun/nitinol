#!/bin/sh
# Fails when the shell's own source references the upstream service host.
#
# Scope: only C/C++ sources under src/ and lib/ are scanned, and only for the upstream project's own
# domain. Upstream URLs that are not fetched by the shell (default plugin source lists, translations,
# template catalogs, documentation) are out of scope, as is src/net/url_open.cpp, which hands a
# user-initiated URL to the desktop's default handler and is intentionally not subject to
# allowed_https_hosts. Network requests the shell itself makes are limited by the HTTPS allowlist in
# src/net/http_client.cpp, which tests/http_client_allowlist_test.cpp exercises.
set -eu

cd "$(dirname "$0")/.."
if grep -RinE --include='*.c' --include='*.cpp' --include='*.h' --include='*.hpp' --include='*.in' \
    'noctalia[.]dev' src lib; then
  exit 1
else
  test "$?" -eq 1
fi
