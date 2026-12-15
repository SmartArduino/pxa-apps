#!/usr/bin/env bash
set -euo pipefail
app_dir="$(cd "$(dirname "$0")/.." && pwd)"
workspace_dir="$(cd "$app_dir/../../.." && pwd)"
: "${1:?Usage: check_render.sh PUBLIC_SDK_ROOT [ARTIFACT_DIR] [--train-pgo]}"
sdk_dir="$1/sdk/guest-cpp"
artifact_dir="${2:-$workspace_dir/local/artifacts/temple-runner/$(date +%Y%m%d-%H%M%S)}"
mkdir -p "$artifact_dir"
flags=(-O2 -fsanitize=address,undefined)
case "${3:-}" in
  --train-pgo) flags=(-O3 -fno-math-errno -fprofile-instr-generate) ;;
  '') ;;
  *) echo "Unknown option: $3" >&2; exit 2 ;;
esac
"${CXX:-clang++}" -std=c++2c -Wno-unknown-attributes "${flags[@]}" \
  -I"$sdk_dir/include" "$app_dir/tests/render_budget.cpp" \
  "$app_dir/renderer.cpp" "$app_dir/core.cpp" "$sdk_dir/src/game.cpp" \
  -o "$artifact_dir/render_budget"
LLVM_PROFILE_FILE="$artifact_dir/runner.profraw" "$artifact_dir/render_budget" | tee "$artifact_dir/render-budget.log"
if [[ "${3:-}" == --train-pgo ]]; then
  "${LLVM_PROFDATA:-llvm-profdata}" merge "$artifact_dir/runner.profraw" -o "$artifact_dir/runner.profdata"
fi
