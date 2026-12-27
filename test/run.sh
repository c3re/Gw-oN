#!/bin/sh
set -e
cd "$(dirname "$0")"
c++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined test_host.cpp -o run_tests
./run_tests
