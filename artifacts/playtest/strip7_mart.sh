#!/bin/bash
# Replay the Mart on the rebuilt binary after the N17 diagnostics were stripped.
# Cold boot, real pad input only, same driver chain as pass 5.
cd /workspace/chats/596c12e3a3a04ba336be3479 || exit 1
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
export LD_LIBRARY_PATH=/workspace/homes/596c12e3a3a04ba336be3479/scratch/sdl-install/lib
T=artifacts/playtest/reports/pass7-strip-mart.txt
pid=$(ss -lptnH 'sport = :19892' | sed -n 's/.*pid=\([0-9]*\).*/\1/p')
if [ -n "$pid" ]; then kill "$pid"; sleep 2; fi
setsid ./build/EmeraldRecomp --bios gbarecomp/bios/gba_bios.bin \
  --rom variants/emerald/roms/emerald_usa.gba --tcp 19892 --frames 9000000 \
  --save build/play/emerald_p7strip.sav variants/emerald/game.toml \
  > logs/p7striprun.log 2>&1 &
echo "emu-pid=$!" >> logs/strip7.log
for i in $(seq 1 120); do
  ss -lntH 'sport = :19892' | grep -q . && break
  sleep 1
done
echo "== $(date +%H:%M:%S) boot may5 lab out mart5 ==" >> "$T"
python3 -u artifacts/playtest/pass5_full.py boot may5 lab out mart5 >> "$T" 2>&1
echo "driver-exit=$? $(date +%H:%M:%S)" >> "$T"
