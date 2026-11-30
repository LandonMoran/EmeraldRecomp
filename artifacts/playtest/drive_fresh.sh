#!/bin/bash
# First invocation starts the graph over, later ones resume it.
pz="$1"; cap="$2"; n=0; fresh="--fresh"
while [ "$n" -lt "$cap" ]; do
  n=$((n+1))
  python3 -u artifacts/playtest/trick_learn.py --puzzle "$pz" $fresh --max-steps 600 >> "artifacts/playtest/learn${pz}_drive.log" 2>&1
  fresh=""
  if grep -q "VAR still [1-9]" "artifacts/playtest/learn${pz}_drive.log" || grep -q "closed True" "artifacts/playtest/learn${pz}_drive.log"; then break; fi
  sleep 2
done
echo "driver done pz=$pz attempts=$n" >> "artifacts/playtest/learn${pz}_drive.log"
