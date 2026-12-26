#!/usr/bin/env bash
# The steps every change goes through. Run from anywhere in Git Bash:
#
#   tools/dev/dev.sh check            Debug build and pasta_checks, then the optimised build/bin/pasta.exe to try out
#   tools/dev/dev.sh menu [folder]    draws every tab of the menu and three overview sheets
#   tools/dev/dev.sh images           the README's menu images, into docs/images
#   tools/dev/dev.sh release-build    Release build of both programs, as the workflow would do it
#   tools/dev/dev.sh finish           after a push to main: waits for the release, checks it, syncs auto-pistol (pushes!)
#
# It never closes PASTA, commits, or pushes main.
set -u
cd "$(dirname "$0")/../.." || exit 1
CMAKE=$(ls -d "/c/Program Files/Microsoft Visual Studio"/*/*/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe | tail -1)
BIN=build/bin

running() { tasklist 2>/dev/null | grep -qi "^$1"; }

# Prints only what matters; the exit code is the build's own.
build() {
    local tree=$1 config=$2; shift 2
    "$CMAKE" --build "$tree" --config "$config" "$@" -v:m 2>&1 | grep -E "error|warning C" |
        grep -vE "_deps.*warning C" | sort -u
    return "${PIPESTATUS[0]}"
}

build_debug() {
    # The Debug program is pasta_debug.exe: it is for the checks and the debugger, far too slow to play with.
    grep -q "VESTA_OUTPUT_NAME.*=pasta_debug" build/debug/CMakeCache.txt 2>/dev/null ||
        "$CMAKE" --preset debug-local -DCMAKE_POLICY_VERSION_MINIMUM=3.5 >build/debug-configure.log 2>&1 ||
        { echo "CONFIGURE FAILED: build/debug-configure.log"; return 1; }
    build build/debug Debug --target vesta pasta_checks pasta_screenshots -- -m
}

# The optimised programs, as the workflow would build them. pasta.exe in build/bin is this one.
RELEASE=build/release-local
build_release() {
    # FreeType still asks for a CMake policy version that current CMake no longer accepts.
    grep -q "VESTA_OUTPUT_NAME.*=pasta$" <(tr -d '\r' <$RELEASE/CMakeCache.txt 2>/dev/null) ||
        "$CMAKE" --preset debug-local -B $RELEASE -DVESTA_OUTPUT_NAME=pasta \
            -DCMAKE_POLICY_VERSION_MINIMUM=3.5 >build/release-configure.log 2>&1 ||
        { echo "CONFIGURE FAILED: build/release-configure.log"; return 1; }
    build $RELEASE Release --target "$@" -- -m:3 -p:CL_MPCount=4
}

case "${1:-}" in
check)
    build_debug || { echo "BUILD FAILED"; exit 1; }
    ./$BIN/pasta_checks.exe | grep -E "FAIL|failed"
    result=${PIPESTATUS[0]}
    if running pasta.exe; then
        echo "NOT UPDATED  pasta.exe is running: ask the user to close it with End, then run this again"
    else
        build_release vesta || { echo "RELEASE BUILD FAILED"; exit 1; }
        ls -l --time-style=+%H:%M $BIN/pasta.exe | awk '{print "ready  build/bin/pasta.exe, optimised, built " $6}'
    fi
    exit "$result"
    ;;
menu)
    out=${2:-build/menu-review}
    mkdir -p "$out"
    ./$BIN/pasta_screenshots.exe --review "$out" | grep -E "FAILED|note"
    folder=$(cygpath -w "$(cd "$out" && pwd)")
    sheet() {
        powershell -NoProfile -ExecutionPolicy Bypass -File tools/dev/sheet.ps1 -Dir "$folder" \
            -Out "$folder\\sheet-$1.png" -Names "$2" && echo "$out/sheet-$1.png"
    }
    sheet combat tab-0-0,tab-0-1,tab-1-0,tab-3-0 &
    sheet visuals tab-2-0,tab-2-1,tab-2-2,tab-2-3,tab-2-4,tab-2-5,tab-2-6 &
    sheet other tab-4-0,tab-5-0,tab-5-1,tab-5-2,tab-5-3,tab-5-4,tab-6-0 &
    wait
    ;;
images)
    ./$BIN/pasta_screenshots.exe docs/images | grep -v "mesh cache"
    git status --short docs/images
    ;;
release-build)
    build_release vesta pasta_loader || { echo "BUILD FAILED"; exit 1; }
    # The loader has one name in both trees: put the Debug one back.
    build build/debug Debug --target pasta_loader -- -p:BuildProjectReferences=false
    echo "release build ok"
    ;;
finish)
    [ "$(git branch --show-current)" = main ] || { echo "not on main"; exit 1; }
    head=$(git rev-parse HEAD)
    run=$(gh run list --workflow release.yml --commit "$head" --limit 1 --json databaseId -q '.[0].databaseId')
    [ -n "$run" ] || { echo "no release run for $head yet: try again in a few seconds"; exit 1; }
    gh run watch "$run" --exit-status --interval 15 >/dev/null || { echo "RELEASE FAILED: gh run view $run"; exit 1; }
    git pull --ff-only -q || exit 1
    # What the loader does: the newest release without an account, and its published checksum.
    feed=$(curl -sL "https://api.github.com/repos/$(gh repo view --json nameWithOwner -q .nameWithOwner)/releases/latest")
    tag=$(echo "$feed" | python -c 'import json,sys; print(json.load(sys.stdin)["tag_name"])')
    for name in pasta.exe pasta_loader.exe; do
        read -r url digest < <(echo "$feed" | NAME=$name python -c '
import json, os, sys
asset = next(a for a in json.load(sys.stdin)["assets"] if a["name"] == os.environ["NAME"])
print(asset["browser_download_url"], asset["digest"].split(":")[1])' | tr -d '\r')
        [ "$(curl -sL "$url" | sha256sum | cut -d' ' -f1)" = "$digest" ] && echo "ok  $tag $name" ||
            { echo "CHECKSUM MISMATCH  $tag $name"; exit 1; }
    done
    git branch -f auto-pistol main && git push -q origin auto-pistol && echo "auto-pistol matches main"
    ;;
*)
    sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
    ;;
esac
