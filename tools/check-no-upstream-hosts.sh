#!/bin/sh
# Fails when the shell's own source references the upstream service host.
#
# Scope: only C/C++ sources under src/ and lib/ and Rust sources under core/ are scanned, and only for the upstream project's own
# domain. Upstream URLs that are not fetched by the shell (default plugin source lists, translations,
# template catalogs, documentation) are out of scope, as is src/net/url_open.cpp, which hands a
# user-initiated URL to the desktop's default handler and is intentionally not subject to
# allowed_https_hosts. Network requests the shell itself makes are limited by the HTTPS allowlist in
# src/net/http_client.cpp, which tests/http_client_allowlist_test.cpp exercises. The Rust core makes one request
# of its own, the ii weather (core/nitinol-services/src/weather): its host is a constant (wttr.in), and it is
# contacted only while `shell.allowed_https_hosts` lists it (the same list, handed over by the C++ side) and
# `shell.offline_mode` is off; the Rust tests cover that policy.
set -eu

cd "$(dirname "$0")/.."
if grep -RinE --include='*.c' --include='*.cpp' --include='*.h' --include='*.hpp' --include='*.in' --include='*.rs' \
    --exclude-dir=target 'noctalia[.]dev' src lib core; then
  exit 1
else
  test "$?" -eq 1
fi
