#!/usr/bin/env bash
# Daedalus editor tests (Linux, headless).
#
# Each folder in scripts/test/editor/ is one test:
#   setup.sh      optional; run first with $WORK (the test's game folder root) and $ASSETS
#   test.cfg      console commands run in the editor; must end with "quit".
#                 @ASSETS@ is replaced by the folder setup.sh wrote into.
#   expect.txt    lines the log must contain (fixed text). A line starting with "!"
#                 must not appear; "#" starts a comment.
#   game.args     optional; a second run with the editor off and these arguments
#                 (e.g. +dmap and +map of a level the first run saved)
#   game.expect   what that second run's log must contain, as expect.txt
#
# usage: [SHARD=1/6] run_editor_tests.sh <path-to-binary> [test ...]
# Needs: Xvfb, a Vulkan driver (Mesa's lavapipe works without a GPU), python3.

set -uo pipefail

BIN="$(realpath "$1")"
shift
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
TESTS=("$@")
if [ ${#TESTS[@]} -eq 0 ]; then
	for d in "$HERE"/editor/*/; do TESTS+=("$(basename "$d")"); done
fi
# SHARD=2/6: only the second of six parts, for CI jobs side by side. The longest tests are dealt out
# first (they take minutes in software), then the rest in turn, so the parts take about as long
if [ -n "${SHARD:-}" ]; then
	part="${SHARD%/*}" parts="${SHARD#*/}"
	LONG="debugger guimake graphs script guidebug ragdoll pickups rules guistyles guimasks guilooks kit areas guianims"
	ordered=()
	for t in $LONG; do for n in "${TESTS[@]}"; do [ "$n" = "$t" ] && ordered+=("$n"); done; done
	for n in "${TESTS[@]}"; do case " $LONG " in *" $n "*) ;; *) ordered+=("$n") ;; esac; done
	TESTS=()
	for i in "${!ordered[@]}"; do [ $((i % parts + 1)) -eq "$part" ] && TESTS+=("${ordered[$i]}"); done
	echo "part $SHARD: ${TESTS[*]}"
	[ -n "${LIST_ONLY:-}" ] && exit 0
fi

if [ -z "${DISPLAY:-}" ]; then
	Xvfb :96 -screen 0 1920x1080x24 >/dev/null 2>&1 &
	XVFB_PID=$!
	export DISPLAY=:96
	sleep 2
fi
export ALSOFT_DRIVERS=null

check() {	# check <log> <expect file>; prints what's missing, returns 1 if anything is
	local log="$1" expect="$2" bad=0
	while IFS= read -r line || [ -n "$line" ]; do
		[ -z "$line" ] && continue
		case "$line" in
			\#*) continue ;;
			!*) if grep -qF -- "${line:1}" "$log"; then echo "    found what shouldn't be there: ${line:1}"; bad=1; fi ;;
			*) if ! grep -qF -- "$line" "$log"; then echo "    missing: $line"; bad=1; fi ;;
		esac
	done < "$expect"
	return $bad
}

failed=0
for name in "${TESTS[@]}"; do
	dir="$HERE/editor/$name"
	if [ ! -f "$dir/test.cfg" ] || [ ! -f "$dir/expect.txt" ]; then echo "FAIL $name: there's no such test"; failed=1; continue; fi
	WORK="$(mktemp -d)"
	ASSETS="$WORK/assets"
	export WORK ASSETS REPO
	mkdir -p "$ASSETS"
	cp -r "$REPO/content" "$WORK/content"
	# the shaders are made by a build, not kept in git: a job that tests a build made elsewhere has them beside it
	if [ ! -d "$WORK/content/renderprogs2" ] && [ -d "$(dirname "$BIN")/content/renderprogs2" ]; then
		cp -r "$(dirname "$BIN")/content/renderprogs2" "$WORK/content/"
	fi
	if [ -f "$dir/setup.sh" ]; then
		bash "$dir/setup.sh" || { echo "FAIL $name: setup failed"; failed=1; continue; }
	fi
	sed "s|@ASSETS@|$ASSETS|g" "$dir/test.cfg" > "$WORK/content/editortest.cfg"

	start=$SECONDS
	LOG="$WORK/editor.log"
	timeout -s KILL 900 "$BIN" \
		+set fs_basepath "$WORK" +set fs_savepath "$WORK/save" \
		+set r_fullscreen 0 +set com_skipIntroVideos 1 \
		+set r_windowWidth 1280 +set r_windowHeight 800 +set editor_showWelcome 0 \
		+wait 15 +exec editortest.cfg > "$LOG" 2>&1
	status=$?
	ok=1
	[ "$status" -eq 0 ] || { echo "    the editor exited with status $status"; ok=0; }
	check "$LOG" "$dir/expect.txt" || ok=0

	if [ "$ok" -eq 1 ] && [ -f "$dir/game.args" ]; then
		GLOG="$WORK/game.log"
		# shellcheck disable=SC2046
		timeout -s KILL 900 "$BIN" \
			+set fs_basepath "$WORK" +set fs_savepath "$WORK/save" \
			+set r_fullscreen 0 +set com_skipIntroVideos 1 +set editor 0 \
			$(cat "$dir/game.args") +wait 10 +quit > "$GLOG" 2>&1
			status=$?
		[ "$status" -eq 0 ] || { echo "    the game exited with status $status"; ok=0; }
		[ -f "$dir/game.expect" ] && { check "$GLOG" "$dir/game.expect" || ok=0; }
		LOG="$GLOG"
	fi

	if [ "$ok" -eq 1 ]; then
		echo "PASS $name ($((SECONDS - start))s)"
		# what happened in play, when a few tests are looked into (CI: from_run)
		[ -z "${VERBOSE:-}" ] || grep -hE "^Play log:|^LOADED|^SKIPPED" "$WORK/editor.log" || true
		[ -n "${KEEP:-}" ] || rm -rf "$WORK"	# KEEP=1 keeps the logs of passing tests too
	else
		echo "FAIL $name (log: $LOG)"
		echo "----- what the editor said (Editor:, problems, rules, opened) -----"
		grep -E "^Editor: |problem|^rule|opened |ERROR" "$WORK/editor.log" | head -n 80
		echo "----- warnings, other than missing pictures and fonts -----"
		grep -E "WARNING" "$WORK/editor.log" | grep -v -E "Couldn't load image|Could not load font|OSPathToRelativePath" | head -n 30
		if [ "$LOG" != "$WORK/editor.log" ]; then
			echo "----- the game's errors and warnings -----"
			grep -n -B 3 -A 3 -E "Error|ERROR|WARNING" "$LOG" | grep -v -E "Couldn't load image|Could not load font" | head -n 60
		fi
		echo "----- the last of it, before it shut down -----"
		sed '/^CleanupShell();/,$d' "$LOG" | grep -v -E "Couldn't load image|Could not load font" | tail -n 150
		failed=1
	fi
done

[ -n "${XVFB_PID:-}" ] && kill "$XVFB_PID" 2>/dev/null
exit $failed
