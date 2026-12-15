# The turn views (octree step 6a), twice each, on the HD 620; results in OUT.
cd /home/mpt/git/lanterns-reach
OUT=${OUT:-/tmp/turn-out}; mkdir -p "$OUT"
for k in 1 2; do for f in turn-mountains stand-mountains turn-ground-3d stand-ground-3d turn-far-field stand-far-field; do
  timeout 400 env DISPLAY=:0 ./build-release/beacon --scenario attic/prototypes/verdict-matrix/turn/$f.json --gpu-report --dump-telemetry "$OUT/$f-$k.json" > "$OUT/$f-$k.log" 2>&1; echo "$f-$k $?" >> "$OUT/status"
done; done; echo DONE >> "$OUT/status"
