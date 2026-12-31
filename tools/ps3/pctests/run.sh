#!/bin/bash
# Builds and runs the tests that need no console and no game data.
#
#   tools/ps3/pctests/run.sh
set -e
cd "$(dirname "$0")/../../.."
out=${BUILD_DIR:-build-pctests}
mkdir -p "$out"

failed=0
for source in tools/ps3/pctests/*_test.cpp; do
   name=$(basename "$source" .cpp)
   g++ -O2 -Wall -o "$out/$name" "$source"
   if "$out/$name" > "$out/$name.txt" 2>&1; then
      echo "ok      $name: $(tail -n 1 "$out/$name.txt")"
   else
      echo "FAILED  $name"
      cat "$out/$name.txt"
      failed=1
   fi
done
exit $failed
