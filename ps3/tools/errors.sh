#!/bin/sh
# Counts the results of tools/cc.py under build/game and groups the errors.
cd "$(dirname "$0")/.." || exit 1
find build/game -name '*.status' -exec cat {} + | sed 's/ok/ok\n/g;s/failed/failed\n/g' | sort | uniq -c
find build/game -name '*.status' | xargs grep -l failed | sed 's/status$/log/' > build/failed.txt
xargs grep -h 'error:' < build/failed.txt | sed -E "s/^[^ ]+ (fatal )?error: //; s/['‘][^'’]*['’]/X/g" | sort | uniq -c | sort -rn | head -${1:-40}
