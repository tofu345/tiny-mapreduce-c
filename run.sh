#!/usr/bin/sh

# export MAPREDUCE_M='40'
export MAPREDUCE_R='4'

plugin="${1:-./build/wordcounter.so}"

./build/mapreduce-worker "$plugin" &
w1=$!
./build/mapreduce-worker "$plugin" &
w2=$!
./build/mapreduce-worker "$plugin" &
w3=$!
./build/mapreduce-server ./inputs/test.txt

kill "$w1" "$w2" "$w3" 2>/dev/null || true
