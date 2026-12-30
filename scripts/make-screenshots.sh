#!/bin/bash
# Regenerate the README screenshots (docs/screenshots/*.png) headlessly:
# run the game in detached tmux sessions, capture the pane (with colors),
# and render the character grid with scripts/render_shot.py (PIL + DejaVu
# Sans Mono). Touches only tmux sessions named shot-play / shot-auto.
set -u
cd "$(dirname "$0")/.."
export AITETRIS_SESSIONS=/tmp/shot-sessions
export AITETRIS_NO_SAVE=1
export AITETRIS_LOG_DIR=/tmp/shot-logs
mkdir -p "$AITETRIS_SESSIONS" "$AITETRIS_LOG_DIR"

tmux kill-session -t shot-play 2>/dev/null
tmux kill-session -t shot-auto 2>/dev/null

# --- human play: steer a dozen pieces into varied columns ---
tmux new-session -d -s shot-play -x 46 -y 34 "./build/aitetris play 0"
sleep 2
for seq in "Right Right Right Right Right j" "Left Left Left Left j" \
           "Right Right Right j" "a Left j" "Right Right Right Right j" \
           "j j j j" "Left Left Left j" "Right Right j" \
           "Right Right Right Right Right Right j" "Left j"; do
  for k in $seq; do tmux send-keys -t shot-play "$k"; sleep 0.15; done
  for i in $(seq 1 30); do tmux send-keys -t shot-play j; sleep 0.03; done
  sleep 1.0
done
sleep 1
tmux capture-pane -p -e -t shot-play > /tmp/cap-play.txt
tmux kill-session -t shot-play

# --- search-actor autoplay ---
tmux new-session -d -s shot-auto -x 46 -y 34 \
  "./build/aitetris autoplay --policy search"
sleep 15
tmux capture-pane -p -e -t shot-auto > /tmp/cap-auto.txt
tmux kill-session -t shot-auto

python3 scripts/render_shot.py /tmp/cap-play.txt docs/screenshots/gameplay.png
python3 scripts/render_shot.py /tmp/cap-auto.txt docs/screenshots/autoplay-search.png
