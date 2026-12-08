#!/bin/sh
# tools/lift.sh: the catalog and the lift on the netlab builder, in the recoil
# slot's workspace (nothing derived from the game comes back here). The first
# time, game/Recoil.exe is copied up from GAME (default game/).
#   tools/lift.sh            # catalog (if none yet) + lift
#   tools/lift.sh --catalog  # the catalog again too
NETLAB=${NETLAB:-/f/projects/tools/recomp-netlab}
B=${BUILDER:-root@builder-clangcl-140}
W=/work/slots/recoil/recoil
PY=${BUILDER_PY:-/root/sof-lift/bin/python3}       # a venv with capstone + pefile
ROOT=$(cd "$(dirname "$0")/.." && pwd)
GAME=${GAME:-$ROOT/game}
LOG=${LOG:-/tmp/recoil-lift.log}
timeout -k 5 60 ssh -n "$B" "mkdir -p $W/game $W/work"
timeout -k 5 60 ssh -n "$B" "test -f $W/game/Recoil.exe" ||
  timeout -k 5 120 scp -q "$GAME/Recoil.exe" "$B:$W/game/Recoil.exe"
# the scripts and the toolkit go up with tools/farm.sh's sync; run that first
cat_step="test -f work/functions.json || PCRECOMP=../pcrecomp $PY tools/catalog.py &&"
[ "$1" = --catalog ] && cat_step="PCRECOMP=../pcrecomp $PY tools/catalog.py &&"
timeout -k 10 590 ssh -n "$B" "cd $W && $cat_step PCRECOMP=../pcrecomp $PY run_lift.py" > "$LOG" 2>&1
rc=$?
grep -E "Functions:|coverage|entries|ERROR|Error|Traceback" "$LOG" | tail -12
exit $rc
