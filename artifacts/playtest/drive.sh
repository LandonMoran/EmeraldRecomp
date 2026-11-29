#!/bin/bash
# Resume the walker until the room completes, closes, or the attempt budget runs out.
pz="$1"; n=0
while [ "$n" -lt "${2:-10}" ]; do
  n=$((n+1))
  python3 -u artifacts/playtest/trick_learn.py --puzzle "$pz" --max-steps 600 >> "artifacts/playtest/learn${pz}_drive.log" 2>&1
  if grep -q "VAR still [1-9]" "artifacts/playtest/learn${pz}_drive.log" || grep -q "closed True" "artifacts/playtest/learn${pz}_drive.log"; then break; fi
  sleep 2
done
echo "driver done pz=$pz attempts=$n" >> "artifacts/playtest/learn${pz}_drive.log"
