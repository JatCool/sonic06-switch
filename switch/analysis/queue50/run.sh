#!/bin/sh
# From the repository root: switch/analysis/queue50/run.sh <output exe>
# render_command.h is copied so that its #include "video.h" finds the stand-in.
set -e
D=$(dirname "$0"); O=$(dirname "$1"); cp MarathonRecomp/gpu/render_command.h "$D/video.h" "$D/t.cpp" "$O/"
g++ -std=c++20 -O2 -Wall -march=x86-64-v2 -I "$O" -I thirdparty/concurrentqueue "$O/t.cpp" -o "$1" && "$1"
