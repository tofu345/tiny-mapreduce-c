#!/usr/bin/sh

#export MAPREDUCE_M='40'
export MAPREDUCE_R='1'

plugin="${1:-./build/wordcounter.so}"
valgrind="valgrind --leak-check=full --show-leak-kinds=all"

./build/mapreduce-worker "$plugin" 6943 localhost 6942 &
w1=$!
./build/mapreduce-worker "$plugin" 6944 localhost 6942 &
w2=$!
./build/mapreduce-worker "$plugin" 6945 localhost 6942 &
w3=$!
$valgrind ./build/mapreduce-server 6942 ./inputs/test.txt

kill "$w1" "$w2" "$w3" 2>/dev/null || true
rm mapreduce-part-*
