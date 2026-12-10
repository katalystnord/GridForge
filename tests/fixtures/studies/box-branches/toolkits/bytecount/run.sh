#!/bin/sh
# A derive toolkit for the tests (toolkits spec 4): the size in bytes of
# each file the job hands it, one line each, in results/sizes.csv.
set -eu
job=$1
cd "$job"
grep -q '"stage": "derive"' job.json || { echo "bytecount: not a derive job" >&2; exit 2; }
echo "input,bytes" > results/sizes.csv
for f in inputs/results/*; do
    echo "$f,$(wc -c < "$f" | tr -d ' ')" >> results/sizes.csv
done
printf '{"toolkit": "bytecount", "trust": "derived"}\n' > results/results.json
echo '{"type": "progress", "fraction": 1, "text": "counted"}'
echo '{"type": "file", "path": "results/sizes.csv"}'
