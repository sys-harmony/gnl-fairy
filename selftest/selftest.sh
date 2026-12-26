#!/bin/bash
# selftest.sh [case...]: the tester tests itself. It must pass the reference
# project in project/ without a warning, and catch each copy of it that a patch
# of bugs/ breaks. All are solutions to the subject, hence in a private
# repository: fairy-selftest, cloned beside this one, or the folder
# SELFTEST_FIXTURES names. The header of a patch says:
#   flags: <flags>   what run.sh is given (-x)
#   git: no          the project is not a git repository
#   exit: 0          the bug only warns
#   expect: <line>   a line the output must have
#   never: <line>    a line it must not have
# With SELFTEST_LOGS set to a folder, the trace of each run is kept there.

set -u

SELF=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(dirname "$SELF")
TESTER=$(basename "$REPO")
FIXTURES=${SELFTEST_FIXTURES:-$(dirname "$REPO")/fairy-selftest/${TESTER%-fairy}}
[[ -d $FIXTURES/project && -d $FIXTURES/bugs ]] || {
    echo "$0: no project or bugs in $FIXTURES: they are solutions, hence in a private repository" >&2
    exit 2
}
WORK=$(mktemp -d "/tmp/$TESTER-selftest.XXXXXX") || exit 1
trap 'rm -rf "$WORK"' EXIT
[[ -z ${SELFTEST_LOGS:-} ]] || mkdir -p "$SELFTEST_LOGS" || exit 1

# check <case> [patch]: runs the tester, as cloned, on a git repository of the
# reference project, the patch applied; says whether it did what was expected
check() {
    local name=$1 patch=${2:-} dir=$WORK/$1 want=0 flags="" git="" rc line issues=()
    mkdir "$dir" && cp -R "$FIXTURES/project/." "$dir" || return 1
    if [[ -n $patch ]]; then
        patch -s -p1 -d "$dir" < "$patch" || { echo "✘ $name: the patch does not apply"; return 1; }
        want=$(sed -n 's/^exit: //p' "$patch")
        want=${want:-1}
        flags=$(sed -n 's/^flags: //p' "$patch")
        git=$(sed -n 's/^git: //p' "$patch")
    fi
    if [[ $git != no ]]; then
        git -C "$dir" init -q && git -C "$dir" add -A \
            && git -C "$dir" -c user.name=selftest -c user.email=selftest@localhost commit -qm "$name" || return 1
    fi
    cp -R "$REPO" "$dir/$TESTER" || return 1
    (cd "$dir" && "./$TESTER/run.sh" $flags ${SELFTEST_LOGS:+"--log=$SELFTEST_LOGS/$name.log"}) > "$dir.out" 2>&1
    rc=$?
    [[ $rc -eq $want ]] || issues+=("exit status $rc, expected $want")
    [[ -n $patch ]] || ! grep -q '^⚠ warnings above' "$dir.out" || issues+=("warnings on the reference")
    while IFS= read -r line; do
        grep -qF -- "$line" "$dir.out" || issues+=("missing: $line")
    done < <([[ -z $patch ]] || sed -n 's/^expect: //p' "$patch")
    while IFS= read -r line; do
        ! grep -qF -- "$line" "$dir.out" || issues+=("not expected: $line")
    done < <([[ -z $patch ]] || sed -n 's/^never: //p' "$patch")
    if [[ ${#issues[@]} -eq 0 ]]; then
        printf '✔ %s\n' "$name"
        return 0
    fi
    printf '✘ %s\n' "$name"
    printf '   ↳ %s\n' "${issues[@]}"
    sed 's/^/     | /' "$dir.out"
    return 1
}

failed=0
cases=("$@")
[[ $# -gt 0 ]] || cases=(reference $(cd "$FIXTURES/bugs" && ls *.patch | sed 's/\.patch$//'))
for name in "${cases[@]}"; do
    if [[ $name == reference ]]; then check reference; else check "$name" "$FIXTURES/bugs/$name.patch"; fi || failed=1
done
exit $failed
