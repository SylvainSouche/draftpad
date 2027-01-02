#! /usr/bin/env atf-sh
# The Python client against the server, as a program of its own would be.

python_client_head() { atf_set timeout 600; }
python_client_body()
{
    root=$(cd "$(atf_get_srcdir)/../../../../.." && pwd)
    system=$(basename "$(dirname "$(atf_get_srcdir)")")
    PATH=$root/build/$system/lib:$PATH # where Windows looks for libraries
    export PATH
    for python in python3 python3.14 python3.13 python3.12 python3.11; do
        command -v $python > /dev/null && break
    done
    $python -B "$root/Clients/python/test_client.py" \
        "$(command -v dpserver)" > out 2>&1 && return
    cat out
    atf_fail "the client's tests"
}

atf_init_test_cases() { atf_add_test_case python_client; }
