#!/bin/bash
# Pass 10 audio session: one cold boot, real pad input, to the Oldale Mart and
# back out. Same driver as pass 9; new save/log/report names so pass 9 is kept.
cd /workspace/chats/596c12e3a3a04ba336be3479 || exit 1
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
export LD_LIBRARY_PATH=/workspace/homes/596c12e3a3a04ba336be3479/scratch/sdl-install/lib
pid=$(ss -lptnH 'sport = :19892' | sed -n 's/.*pid=\([0-9]*\).*/\1/p')
if [ -n "$pid" ]; then kill "$pid"; sleep 2; fi
rm -f build/play/emerald_p10.sav
setsid ./build/EmeraldRecomp --bios gbarecomp/bios/gba_bios.bin \
  --rom variants/emerald/roms/emerald_usa.gba --tcp 19892 --frames 9000000 \
  --save build/play/emerald_p10.sav variants/emerald/game.toml \
  > logs/p10run.log 2>&1 &
echo "emu-pid=$!"
for i in $(seq 1 120); do
  ss -lntH 'sport = :19892' | grep -q . && break
  sleep 1
done
ss -lntH 'sport = :19892' | grep -q . && echo "listening"
