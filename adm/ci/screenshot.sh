#!/bin/bash

# Capture a screenshot of the running application.
# Supports X11 (scrot) and Wayland sessions (weston-screenshooter,
# which requires the weston compositor started with --debug).

anImg=$1
aDelay=$2
anApp=$3

"$anApp" $4 $5 $6 $7 $8 $9 &
anAppPid=$!

# weston-screenshooter may hang forever with the compositor GL renderer,
# and some versions ignore the argument, writing a timestamped file
# into the current directory instead
wlCapture() {
  rm -f wayland-screenshot-*.png
  timeout 15 weston-screenshooter "$anImg" || true
  if [ ! -s "$anImg" ]; then
    aShotFile=$(ls -t wayland-screenshot-*.png 2>/dev/null | head -n 1)
    [ -n "$aShotFile" ] && mv -f "$aShotFile" "$anImg"
  fi
}

rm -f "$anImg"
if [ -n "$WAYLAND_DISPLAY" ]; then
  # Wayland session - weston-screenshooter captures the whole screen,
  # it has no delay option, so just wait before capturing
  sleep $aDelay
  wlCapture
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
    wlCapture
  else
    scrot -d 1 -F "$anImg"
  fi
fi

kill $anAppPid
