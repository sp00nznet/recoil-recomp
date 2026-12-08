#!/bin/sh
# tools/farm.sh [cmake args...]: build on the netlab farm in the recoil slot,
# on the builder that holds the slot's lift (game/, work/ and src/recomp/gen
# live there, never here). The exe comes back to build-farm-recoil/.
NETLAB=${NETLAB:-/f/projects/tools/recomp-netlab}
LOG=${LOG:-/tmp/recoil-farm.log}
BUILDER=${BUILDER:-root@builder-clangcl-140} timeout -k 10 590 "$NETLAB/netlab" build recoil-recomp --slot recoil -- "$@" \
  > "$LOG" 2>&1
rc=$?
grep -E "error|build wall|->" "$LOG" | grep -v "warning" | tail -15
grep -q "error:\|errors generated\|FAILED" "$LOG" && exit 1
exit $rc
