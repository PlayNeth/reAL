# what the test scripts share (sourced)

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

# <what a program wrote to stderr>: did Wine's PulseAudio driver end it as the process went away?  It happens about once in
# 240 programs that end while they play, with or without reAL (tests/wineexit.c shows it with neither DirectSound nor
# reAL): a thread is stopped while it holds the driver's lock, and glibc aborts the next one to wait for it, exit code 1.
wine_fell() { grep -q '__pthread_mutex_cond_lock_full.*FUTEX_OWNER_DIED' "$1"; }
