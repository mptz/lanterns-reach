cd /tmp/matrix
run() { # build scenario tag
  if [ $1 = main ]; then B=/tmp/mainwt/build-release/beacon; D=/tmp/mainwt; else B=/home/mpt/git/lanterns-reach/build-release/beacon; D=/home/mpt/git/lanterns-reach; fi
  (cd $D && timeout 400 env DISPLAY=:0 $B --scenario /tmp/matrix/scn/$2.json --gpu-report --dump-telemetry /tmp/matrix/out/$1-$3.json > /tmp/matrix/out/$1-$3.log 2>&1); echo "$1 $3 $?" >> /tmp/matrix/status
}
for s in $(ls scn | grep '^ground-' | sed 's/.json//'); do run main $s $s; run octree $s $s; done
for k in 1 2; do for s in walk-ground-3d walk-mountains walk-far-field; do run main $s $s-$k; run octree $s $s-$k; done; done
echo DONE >> /tmp/matrix/status
