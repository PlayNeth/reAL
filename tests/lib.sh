# what tests/suite.sh, regress.sh and dsreg.sh share (sourced)

# <folder>: its whole path, emptied, and made where it is not there.  Only a folder these scripts made is emptied (it has
# their mark): the name comes from the environment, where it may mean something else.
fresh() {
    mkdir -p "$1" || exit 2
    local d; d=$(cd "$1" && pwd) || exit 2
    if [ ! -e "$d/.real-tests" ] && [ -n "$(ls -A "$d")" ]; then
        echo "$d has files that are not these tests': give another OUT" >&2; exit 2
    fi
    find "$d" -mindepth 1 -delete; : > "$d/.real-tests"
    echo "$d"
}
