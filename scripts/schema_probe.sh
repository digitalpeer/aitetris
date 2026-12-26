#!/usr/bin/env bash
# schema_probe.sh — measure candidate feature schemas against a training CSV.
#
# For each candidate schema:
#   unique       distinct feature vectors
#   repeat%%     rows whose vector occurs >=2 times (generalization signal)
#   consist      vectors with a single label (low Bayes floor)
#   maj-acc%%    majority-label accuracy ceiling
# Schemas:
#   s0 current: piece,next,h0..h9,holes,bump      (14 fine attrs — ~99% unique)
#   s1 piece,next,holes,bump                        (4 coarse)
#   s2 s1 + maxH,sumH                                 (6)
#   s3 s2 + wellDepth,wells                         (8)
#   s4 s3 + mean height bucket                            (9)
#   s5 s4 + maxH bucket (int(maxH/5))                    (10)
#   s6 piece,next,holes,bump,maxH                        (5)
#   s7 s6 + int(sumH/20) (coarse aggregate)               (6)
#   s8 s7 + wells,int(wellDepth/2)                        (8)
#   s9 s7 + danger cols (h>=12),int(wellDepth/2)          (8)
#
# usage: schema_probe.sh training.csv
set -euo pipefail
CSV="${1:-sessions/search2/training.csv}"
TAB=$(printf '\t')

awk -F, -v TAB="$TAB" '
BEGIN { OFS = TAB }
{
  piece=$1; nx=$2; holes=$13; bump=$14
  maxH=0; sumH=0
  for (i=3;i<=12;i++){h=$i+0; if(h>maxH)maxH=h; sumH+=h}
  wells=0; wellDepth=0
  for (i=0;i<10;i++) H[i]=$i+3
  for (i=0;i<10;i++){
    l=(i==0)?H[0]:H[i-1]; r=(i==9)?H[9]:H[i+1]
    nb=(l<r?l:r); d=nb-H[i]
    if(d>0){wells++; if(d>wellDepth)wellDepth=d}
  }
  label=$16 $17
  mean=int(sumH/10); maxb=int(maxH/5)
  print "s0", piece "," nx "," $3 "," $4 "," $5 "," $6 "," $7 "," $8 "," $9 "," $10 "," $11 "," $12 "," holes "," bump, label
  print "s1", piece "," nx "," holes "," bump, label
  print "s2", piece "," nx "," holes "," bump "," maxH "," sumH, label
  print "s3", piece "," nx "," holes "," bump "," maxH "," sumH "," wellDepth "," wells, label
  print "s4", piece "," nx "," holes "," bump "," maxH "," sumH "," wellDepth "," wells "," mean, label
  print "s5", piece "," nx "," holes "," bump "," maxH "," sumH "," wellDepth "," wells "," mean "," maxb, label
  danger=0; for (i=0;i<10;i++) if (H[i]>=12) danger++
  print "s6", piece "," nx "," holes "," bump "," maxH, label
  print "s7", piece "," nx "," holes "," bump "," maxH "," int(sumH/20), label
  print "s8", piece "," nx "," holes "," bump "," maxH "," int(sumH/20) "," wells "," int(wellDepth/2), label
  print "s9", piece "," nx "," holes "," bump "," maxH "," int(sumH/20) "," danger "," int(wellDepth/2), label
}' "$CSV" | sort -t"$TAB" -k1,1 -k2,2 | awk -F"$TAB" -v TAB="$TAB" '
{
  schema=$1; key=$2; label=$3
  if (key != prevkey || schema != prevschema) {
    if (prevschema != "") flush()
    prevschema=schema; prevkey=key
    delete seenlab
    keytot=0; mx=0; nl=0
  }
  if (!(label in seenlab)) { seenlab[label]=0; nl++ }
  seenlab[label]++
  keytot++
  rows[schema]++
  if (seenlab[label]>mx) mx=seenlab[label]
}
function flush() {
  uniq[prevschema]++
  maj[prevschema]+=mx
  if (nl==1) consist[prevschema]++
  if (keytot>=2) rep[prevschema]+=keytot
}
END {
  flush()
  n=split("s0 s1 s2 s3 s4 s5 s6 s7 s8 s9", order, " ")
  for (i=1;i<=n;i++) {
    s=order[i]
    printf "%-3s rows=%d unique=%d (%.2f%%) repeat-rows=%d (%.1f%%) consist-vecs=%d maj-acc=%.1f%%\n",
           s, rows[s], uniq[s], 100*uniq[s]/rows[s], rep[s]+0, 100*(rep[s]+0)/rows[s], consist[s]+0, 100*(maj[s]+0)/rows[s]
  }
}'