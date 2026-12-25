#!/bin/sh
# Work/PaperMapSample の 2 枚を PNG にする（画面は出さない）。後ろに p を付けると、机なしの紙だけにする。
W=$(cygpath -m "$PWD/Work/PaperMapSample"); H=${1:+#$1}
for n in south world; do "/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" --headless=new --disable-gpu --no-first-run --disable-sync --allow-file-access-from-files --default-background-color=00000000 --user-data-dir="$W/edge" --window-size=2540,1837 --hide-scrollbars --timeout=120000 --virtual-time-budget=60000 --screenshot="$W/$n$1.png" "file:///$W/$n.html$H" 2>/dev/null; done; ls -la "$W"/*.png
