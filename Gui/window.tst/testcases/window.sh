#! /usr/bin/env atf-sh
# The window, driven without a screen by draftpad itself.

# The workspace: this runs in Gui/window.tst/build/<os>-<arch>/tests.
root() { (cd "$(atf_get_srcdir)/../../../../.." && pwd); }
file() # a file of the workspace, as the program names it
{
    cygpath -m "$(root)/$1" 2>/dev/null || echo "$(root)/$1"
}

# window ARGUMENTS: runs draftpad, and fails with the checks that failed.
window()
{
    # The draftpad just built, which has no plugins beside it.
    lib=build/$(basename "$(dirname "$(atf_get_srcdir)")")/lib
    DRAFTPAD_PLUGIN_PATH=$(file "$lib")
    PATH=$(root)/$lib:$PATH # where Windows looks for libraries
    export DRAFTPAD_PLUGIN_PATH PATH
    QT_QPA_PLATFORM=offscreen draftpad "$@" > out 2> err && return
    echo "exit $?"
    grep '^FAIL' out
    tail -5 out err
    atf_fail "draftpad $*"
}

selftest_head() { atf_set timeout 900; }
selftest_body()
{
    LC_ALL=C window --selftest
}

# Decimal commas: numbers are still written and read with points.
selftest_french_head() { atf_set timeout 900; }
selftest_french_body()
{
    LC_ALL=fr_FR.UTF-8 window --selftest
}

# One change to the largest sample, against the same one without a window.
change_time_head() { atf_set timeout 600; }
change_time_body()
{
    window --selftest "$(file test/samples/building/house.json)"
    cat out
}

screenshots_head() { atf_set timeout 300; }
screenshots_body()
{
    window --screenshots . "$(file docs/demo/plate.json)"
    atf_check test -s window.png
}

atf_init_test_cases()
{
    for t in selftest selftest_french change_time screenshots; do
        atf_add_test_case $t
    done
}
