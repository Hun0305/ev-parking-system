#!/bin/bash
# 사용법: run.sh [node|known_issues]   STM1, STM2 펌웨어를 빌드해 동시에 시험한다.
# 필요: arm-none-eabi-gcc, Renode 1.16.1 의 renode-test
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
suite=${1:-node}
test_cmd=${RENODE_TEST:-renode-test}
"$here/build.sh" 1 && "$here/build.sh" 2 || exit 1
wait2=5.1; [ "$suite" = known_issues ] && wait2=0.1   # STM2 는 부팅 5초 뒤부터 LoRa 명령을 본다
run() { $test_cmd -r "$here/build/result$1" --variable "ELF:$here/build/stm$1/fw.elf" "${@:2}" "$here/$suite.robot" >"$here/build/result$1.log" 2>&1; }
run 1 & p1=$!
run 2 --variable H1:HALL03 --variable H2:HALL04 --variable FLAME:0 --variable "BOOT_WAIT:$wait2" & p2=$!
rc=0; wait $p1 || rc=1; wait $p2 || rc=1
for b in 1 2; do echo "== STM$b"; grep -a "Finished test" "$here/build/result$b.log" || tail -5 "$here/build/result$b.log"; done
exit $rc
