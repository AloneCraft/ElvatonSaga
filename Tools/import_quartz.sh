#!/usr/bin/env bash
# Quartz 音楽システム（4.27。Epic の公式の音の教材）の SoundWave を、このプロジェクトの Content/Evs/Audio/Quartz/ へ取り込む台本。
# 実行は主が行う（エディター・ビルド・試験と同じ流儀で、窓は開かない）。使い方：  bash Tools/import_quartz.sh
#
# 手順
#   1. 一覧（Tools/quartz_pick.txt）の元ファイルを、元のプロジェクトから「読むだけ」で、このプロジェクトの
#      Content/Music/Audio/…（元と同じパッケージのパス /Game/Music/Audio/…）へ一時に写す。元のプロジェクトは書き換えない。
#   2. 窓なしのコマンドレット（-run=EvsImportQuartz）が、それを読み込み、SoundWave だけを
#      /Game/Evs/Audio/Quartz/ の下へ新しいパッケージとして複製して保存する（SoundClass・減衰などの参照は外し、記録に出す）。
#   3. 一時に写したファイル（Content/Music）を消す（途中で失敗しても消す）。
#   4. 取り込んだファイルが在ること、元のプロジェクトの物への参照が残っていないことを確かめる。
# 前提：ビルド済みの EvsWorldEditor（コマンドレット EvsImportQuartz を含む版）。同じプロジェクトを開いているエディターがあれば先に閉じる
# （この台本は他のエディターを閉じない）。

set -u

SRC_CONTENT="G:/UE/4.27/Quartz音楽システム/Content"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
PICK="$ROOT/Tools/quartz_pick.txt"
UECMD="G:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
UPROJECT="$ROOT/ElvatonSaga.uproject"
LOG="$ROOT/Work/Scratch/import_quartz.log"
TEMP_ROOT="$ROOT/Content/Music"
DEST_DIR="$ROOT/Content/Evs/Audio/Quartz"
DEST_PKG_ROOT="/Game/Evs/Audio/Quartz"

to_win() { cygpath -m "$1" 2>/dev/null || echo "$1"; }

[ -f "$PICK" ] || { echo "一覧がありません: $PICK"; exit 2; }
[ -d "$SRC_CONTENT" ] || { echo "元のプロジェクトの Content がありません: $SRC_CONTENT"; exit 2; }
[ -f "$UECMD" ] || { echo "UnrealEditor-Cmd.exe がありません: $UECMD"; exit 2; }
if [ -e "$TEMP_ROOT" ]; then
  echo "一時の置き場 $TEMP_ROOT が既にあります。中身を確かめて、消してから実行してください（この台本は、自分で作ったものしか消しません）。"
  exit 2
fi

CREATED_TEMP=0
cleanup() {
  if [ "$CREATED_TEMP" = "1" ] && [ -d "$TEMP_ROOT" ]; then
    rm -rf "$TEMP_ROOT"
    echo "一時に写したファイルを消しました: $TEMP_ROOT"
  fi
}
trap cleanup EXIT

mkdir -p "$ROOT/Work/Scratch"
: > "$LOG"

# 1. 一時に写す（読むだけ）
CREATED_TEMP=1
COUNT=0
while IFS=$'\t' read -r NAME PKG LOOP USE; do
  case "$NAME" in ''|'#'*) continue ;; esac
  case "$PKG" in /Game/Music/Audio/*) ;; *) echo "元のパッケージが /Game/Music/Audio/ の下ではありません: $PKG"; exit 2 ;; esac
  REL="${PKG#/Game/}"
  FOUND=0
  for EXT in uasset uexp ubulk uptnl; do
    if [ -f "$SRC_CONTENT/$REL.$EXT" ]; then
      mkdir -p "$(dirname "$ROOT/Content/$REL")"
      cp "$SRC_CONTENT/$REL.$EXT" "$ROOT/Content/$REL.$EXT"
      FOUND=1
    fi
  done
  if [ "$FOUND" = "0" ]; then echo "元のファイルがありません: $SRC_CONTENT/$REL.uasset"; exit 2; fi
  COUNT=$((COUNT + 1))
  echo "写した: $REL  →  元の参照（これは取り込みで外れる）:"
  grep -a -o '/Game/[A-Za-z0-9_/.-]*' "$SRC_CONTENT/$REL.uasset" | sort -u | grep -v "/$(basename "$REL")" | sed 's/^/    /' | tee -a "$LOG"
done < "$PICK"
echo "一時に写したファイル: $COUNT 個" | tee -a "$LOG"

# 2. コマンドレットで取り込む
MSYS_NO_PATHCONV=1 "$UECMD" "$(to_win "$UPROJECT")" -run=EvsImportQuartz -pick="$(to_win "$PICK")" -dest="$DEST_PKG_ROOT" \
  -unattended -nullrhi -nosplash -nosound -stdout -FullStdOutLogOutput 2>&1 | tee -a "$LOG"
RC=${PIPESTATUS[0]}
echo "コマンドレットの終了コード: $RC" | tee -a "$LOG"

# 3. 一時のファイルは、ここで消す（cleanup も EXIT で消す）
cleanup
CREATED_TEMP=0

# 4. 確かめる
FAIL=0
while IFS=$'\t' read -r NAME PKG LOOP USE; do
  case "$NAME" in ''|'#'*) continue ;; esac
  OUT="$DEST_DIR/$NAME.uasset"
  if [ ! -s "$OUT" ]; then echo "取り込めていません: $OUT" | tee -a "$LOG"; FAIL=1; continue; fi
  EXTERNAL="$(grep -a -o '/Game/[A-Za-z0-9_/.-]*' "$OUT" | sort -u | grep -v "^$DEST_PKG_ROOT/" || true)"
  if [ -n "$EXTERNAL" ]; then
    echo "残った外部参照: $NAME" | tee -a "$LOG"; echo "$EXTERNAL" | sed 's/^/    /' | tee -a "$LOG"; FAIL=1
  else
    echo "取り込み済み・外部参照なし: $NAME ($(wc -c < "$OUT") バイト)" | tee -a "$LOG"
  fi
done < "$PICK"

if [ "$RC" != "0" ] || [ "$FAIL" != "0" ]; then echo "失敗あり。記録: $LOG"; exit 1; fi
echo "完了。記録: $LOG。次は、ゲームの試験 Evs.Game.Audio.*（素材が当たっている音の出どころが Asset になる）"
exit 0
