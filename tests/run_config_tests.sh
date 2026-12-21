#!/usr/bin/env bash
# Config fixtures: `esphome config` must accept every tests/configs/valid-*.yaml
# and reject every tests/configs/invalid-*.yaml. An invalid fixture names the
# expected error in a `# expect: <text>` line, so it fails for the right reason.
# A new fixture needs no edit here. Run from the repo root; ESPHOME overrides
# the esphome executable.
set -uo pipefail
esphome="${ESPHOME:-esphome}"
cd tests/configs || exit 1
fail=0
for f in valid-*.yaml invalid-*.yaml; do
  [ -e "$f" ] || continue
  out="$("$esphome" config "$f" 2>&1)"
  status=$?
  case "$f" in
    valid-*)
      if [ $status -ne 0 ]; then
        echo "FAIL $f: rejected"; echo "$out" | tail -15; fail=1
      else
        echo "ok   $f"
      fi ;;
    invalid-*)
      expect="$(sed -n 's/^# expect: //p' "$f" | head -1)"
      if [ -z "$expect" ]; then
        echo "FAIL $f: no '# expect:' line"; fail=1
      elif [ $status -eq 0 ]; then
        echo "FAIL $f: accepted"; fail=1
      elif ! grep -qF -- "$expect" <<<"$out"; then
        echo "FAIL $f: rejected, but not with: $expect"; echo "$out" | tail -15; fail=1
      else
        echo "ok   $f"
      fi ;;
  esac
done
exit $fail
