#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${1:-$ROOT_DIR/build/kmiller}"

if [[ ! -x "$BIN" ]]; then
  echo "QA failed: binary not executable: $BIN" >&2
  exit 1
fi

# Enter write confinement before creating fixtures or running any QA mode.
# The sandbox runner supplies this marker only to its contained subprocess.
if [[ -z "${KMILLER_QA_SANDBOX_ROOT:-}" ]]; then
  exec python3 "$ROOT_DIR/tools/qa_filesystem_sandbox.py" \
    bash "$ROOT_DIR/tools/qa_headless.sh" "$(realpath "$BIN")"
fi
python3 "$ROOT_DIR/tools/qa_filesystem_sandbox.py" --verify-boundary

TMP_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/kmiller-qa.XXXXXX")"
if [[ "${KMILLER_QA_KEEP:-0}" == "1" ]]; then
  printf 'Preserved QA root: %s\n' "$TMP_ROOT"
else
  trap 'rm -rf "$TMP_ROOT"' EXIT
fi

QA_HOME="$TMP_ROOT/home"
QA_CONFIG="$TMP_ROOT/config"
QA_CACHE="$TMP_ROOT/cache"
QA_DATA="$TMP_ROOT/data"
QA_RUNTIME="$TMP_ROOT/runtime"
QA_DIR="$TMP_ROOT/files"
mkdir -p "$QA_HOME" "$QA_CONFIG" "$QA_CACHE" "$QA_DATA" "$QA_RUNTIME" "$QA_DIR/subdir"
chmod 700 "$QA_RUNTIME"

printf 'hello\n' > "$QA_DIR/alpha.txt"
printf 'world\n' > "$QA_DIR/subdir/beta.txt"
ln -s "$QA_DIR/subdir" "$QA_DIR/link-to-subdir"

echo "QA fixture: $QA_DIR"

QA_COMMAND_TIMEOUT="${KMILLER_QA_COMMAND_TIMEOUT:-120}"
if [[ ! "$QA_COMMAND_TIMEOUT" =~ ^[0-9]+$ ]] || (( QA_COMMAND_TIMEOUT < 30 || QA_COMMAND_TIMEOUT > 300 )); then
  echo "KMILLER_QA_COMMAND_TIMEOUT must be 30..300 seconds" >&2; exit 2
fi

# Headless only: native desktop integration is a separate acceptance gate.
python3 "$ROOT_DIR/tools/qa_isolated_session.py" "$TMP_ROOT" \
  python3 "$ROOT_DIR/tools/qa_bus_boundary_check.py"

run_qa() {
  local name="$1"
  local label="$2"
  shift 2
  local stdout_file="$TMP_ROOT/${name}.stdout"
  local stderr_file="$TMP_ROOT/${name}.stderr"

  python3 "$ROOT_DIR/tools/qa_isolated_session.py" "$TMP_ROOT" \
      timeout -k 5s "${QA_COMMAND_TIMEOUT}s" "$BIN" "$@" \
    >"$stdout_file" 2>"$stderr_file" || {
      echo "QA failed: $label failed" >&2
      echo "--- stdout ---" >&2
      cat "$stdout_file" >&2 || true
      echo "--- stderr ---" >&2
      cat "$stderr_file" >&2 || true
      exit 1
    }
  if [[ -n "${KMILLER_QA_EVIDENCE_DIR:-}" ]]; then
    mkdir -p "$KMILLER_QA_EVIDENCE_DIR"
    cp -- "$stdout_file" "$stderr_file" "$KMILLER_QA_EVIDENCE_DIR/"
  fi
  printf "PASS %s\n" "$label"
}

run_qa ops "fixture operations" --qa-fixture "$QA_DIR"
run_qa symlink-display-policy "symlink display policy checks" --qa-symlink-display-policy
run_qa search-ui "search UI checks" --qa-search-ui "$QA_DIR"
run_qa file-operation-policy "file-operation policy checks" --qa-file-operation-policy "$QA_DIR"
run_qa local-file-policy "local-file/unsupported-location policy checks" --qa-local-file-policy "$QA_DIR"
run_qa archive-policy "archive policy checks" --qa-archive-policy "$QA_DIR"
run_qa settings "settings applier checks" --qa-settings-applier "$QA_DIR"
run_qa search "search policy checks" --qa-search-policy
run_qa context-menu "context menu policy checks" --qa-context-menu-policy "$QA_DIR"
run_qa dialog "dialog text checks" --qa-dialog-text
run_qa archive "archive checks" --qa-archive "$QA_DIR"
run_qa open-with "Open With discovery checks" --qa-open-with "$QA_DIR/alpha.txt"
run_qa ui "UI logic checks" --qa-ui-logic "$QA_DIR"
run_qa ui-regressions "Miller workflow regressions" --qa-ui-regressions "$QA_DIR"
run_qa quicklook "Quick Look widget regressions" --qa-quicklook "$QA_DIR"

EXIT_REPEATS="${KMILLER_QA_EXIT_REPEATS:-10}"
if [[ ! "$EXIT_REPEATS" =~ ^[0-9]+$ ]] || (( EXIT_REPEATS < 1 || EXIT_REPEATS > 100 )); then
  echo "KMILLER_QA_EXIT_REPEATS must be 1..100" >&2; exit 2
fi
for ((i=1; i<=EXIT_REPEATS; ++i)); do
  run_qa "ui-exit-$i" "UI normal-exit regression $i/$EXIT_REPEATS" --qa-ui-logic "$QA_DIR"
done

status=0
stdout_file="$TMP_ROOT/launch.stdout"
stderr_file="$TMP_ROOT/launch.stderr"
python3 "$ROOT_DIR/tools/qa_isolated_session.py" "$TMP_ROOT" \
    timeout -k 5s 5s "$BIN" --path "$QA_DIR" --app-id kmiller-qa \
  >"$stdout_file" 2>"$stderr_file" || status=$?

if [[ "$status" != "0" && "$status" != "124" ]]; then
  echo "QA failed: KMiller exited with status $status" >&2
  echo "--- stdout ---" >&2
  cat "$stdout_file" >&2 || true
  echo "--- stderr ---" >&2
  cat "$stderr_file" >&2 || true
  exit "$status"
fi

if grep -Eiq 'segmentation fault|assert|abort|failed to create|could not load|not found' "$stderr_file"; then
  echo "QA failed: suspicious stderr output" >&2
  cat "$stderr_file" >&2
  exit 1
fi

echo "Headless QA OK: launched at fixture path and stayed alive for smoke window."
