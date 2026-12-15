#!/bin/bash

# Capture a screenshot of the running application.
# Supports X11 (scrot) and Wayland sessions (weston-screenshooter,
# which requires the weston compositor started with --debug).

anImg=$1
aDelay=$2
anApp=$3

"$anApp" $4 $5 $6 $7 $8 $9 &
anAppPid=$!

rm -f "$anImg"
if [ -n "$WAYLAND_DISPLAY" ]; then
  # Wayland session - weston-screenshooter captures the whole screen,
  # it has no delay option, so just wait before capturing
  sleep $aDelay
  weston-screenshooter "$anImg" || rm -f "$anImg"
else
  # X11 session
  scrot -d $aDelay -F "$anImg"
fi

anImgSize=$(wc -c <"$anImg" 2>/dev/null || echo 0)
if [ "$anImgSize" -lt 2000 ]; then
  # retry one more time
  if [ -f "$anImg" ]; then
    mv -f "$anImg" "back-first-${anImg}"
  fi
  if [ -n "$WAYLAND_DISPLAY" ]; then
    sleep 1
    weston-screenshooter "$anImg" || rm -f "$anImg"
  else
    scrot -d 1 -F "$anImg"
  fi
fi

kill $anAppPid
