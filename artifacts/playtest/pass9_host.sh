#!/bin/bash
# Pass 8 audio session: one cold boot, real pad input, to the Oldale Mart and
# back out (the audio probe runs in the field afterwards). Also the Mart replay
# the row-pairing regression needs.
cd /workspace/chats/596c12e3a3a04ba336be3479 || exit 1
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
export LD_LIBRARY_PATH=/workspace/homes/596c12e3a3a04ba336be3479/scratch/sdl-install/lib
T=artifacts/playtest/reports/pass9-host-audio.txt
pid=$(ss -lptnH 'sport = :19892' | sed -n 's/.*pid=\([0-9]*\).*/\1/p')
if [ -n "$pid" ]; then kill "$pid"; sleep 2; fi
setsid ./build/EmeraldRecomp --bios gbarecomp/bios/gba_bios.bin \
  --rom variants/emerald/roms/emerald_usa.gba --tcp 19892 --frames 9000000 \
  --save build/play/emerald_p9.sav variants/emerald/game.toml \
  > logs/p9run.log 2>&1 &
echo "emu-pid=$!" >> logs/pass8.log
for i in $(seq 1 120); do
  ss -lntH 'sport = :19892' | grep -q . && break
  sleep 1
done
echo "== $(date +%H:%M:%S) boot may5 lab out mart5 ==" >> "$T"
python3 -u artifacts/playtest/pass5_full.py boot may5 lab out mart5 >> "$T" 2>&1
echo "driver-exit=$? $(date +%H:%M:%S)" >> "$T"
echo "== $(date +%H:%M:%S) audio probe ==" >> "$T"
python3 -u artifacts/playtest/pass8_audio_probe.py >> "$T" 2>&1
echo "probe-exit=$? $(date +%H:%M:%S)" >> "$T"
