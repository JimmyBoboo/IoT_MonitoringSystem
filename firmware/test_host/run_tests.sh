#!/usr/bin/env bash
# Host tests for Member A's firmware. Needs g++ and OpenSSL headers (libssl-dev); no board.
# The Arduino/ESP-IDF APIs are replaced by small mocks in mocks/, so these tests check the
# firmware's own logic (timing, alarms, commands, OTA bookkeeping, line format), not the
# radio. Hardware behaviour is covered by TC2-TC9 in docs/tests/member-a-tests.md.
# Usage: ./run_tests.sh        ECHO=1 ./build/test_node telemetry   (shows serial output)
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build

FLAGS=(-std=gnu++17 -O0 -g -Wall -Wextra -Wno-deprecated-declarations
       -DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=1 -DDEMO_DELAYS=1
       -Imocks -Iconfig -I../common/include -I../node/include -I../receiver/include)

echo "== compile check against four ESP-IDF variants (Arduino 2.x / 3.0 / 3.2 pinned pioarduino, with CA / 3.3)"
for variant in "-DESP_IDF_VERSION_MAJOR=4 -DESP_IDF_VERSION_MINOR=4 -DMBEDTLS_VERSION_NUMBER=0x021C0000" \
               "-DESP_IDF_VERSION_MAJOR=5 -DESP_IDF_VERSION_MINOR=1" \
               "-DESP_IDF_VERSION_MAJOR=5 -DESP_IDF_VERSION_MINOR=4 -DCOREIOT_ROOT_CA=\"pem\"" \
               "-DESP_IDF_VERSION_MAJOR=5 -DESP_IDF_VERSION_MINOR=5"; do
    for f in ../node/src/*.cpp ../receiver/src/*.cpp; do
        # shellcheck disable=SC2086
        g++ "${FLAGS[@]}" -Werror -fsyntax-only $variant "$f"
    done
    echo "   ok: $variant"
done

echo "== build"
# Behaviour tests use the pinned toolchain's API (ESP-IDF 5.4).
FLAGS+=(-DESP_IDF_VERSION_MAJOR=5 -DESP_IDF_VERSION_MINOR=4)
g++ "${FLAGS[@]}" -o build/test_node test_node.cpp mocks/mock_impl.cpp ../node/src/*.cpp -lcrypto
g++ "${FLAGS[@]}" -o build/test_receiver test_receiver.cpp mocks/mock_impl.cpp \
    ../receiver/src/*.cpp -lcrypto

echo "== run"
fail=0
for s in $(./build/test_node); do
    ./build/test_node "$s" || fail=1
done
./build/test_receiver || fail=1
if [ "$fail" -ne 0 ]; then
    echo "SOME TESTS FAILED"
    exit 1
fi
echo "ALL TESTS PASSED"
