#!/bin/bash
# Run a command, then write this cgroup's peak memory (bytes) to a file.  peak.sh <file> <command...>
file=$1
shift
"$@"
code=$?
cat "/sys/fs/cgroup$(sed -n 's/^0:://p' /proc/self/cgroup)/memory.peak" > "$file"
exit "$code"
