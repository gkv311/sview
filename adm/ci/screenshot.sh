#!/bin/bash

# Capture a screenshot of the running application.
# Supports X11 (scrot) and Wayland sessions (weston-screenshooter,
# which requires the weston compositor started with --debug).

anImg=$1
aDelay=$2
anApp=$3

# application output is redirected into a log file - an early exit leaves
# the screenshot empty, and the reason is found in this log
anAppLog="$anImg.log"
rm -f "$anAppLog"

"$anApp" $4 $5 $6 $7 $8 $9 >"$anAppLog" 2>&1 &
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

# the application should still be alive at this point - an exited-but-unreaped
# process (zombie) would make kill succeed silently, hiding the startup failure
aProcStat=$(ps -o stat= -p "$anAppPid" 2>/dev/null)
if [ -z "$aProcStat" ] || [[ "$aProcStat" == *Z* ]] || [[ "$aProcStat" == *X* ]]; then
  echo "::error::Application has exited before the screenshot was taken (state '$aProcStat'):"
  cat "$anAppLog"
  exit 1
fi

kill $anAppPid 2>/dev/null
wait $anAppPid
echo "Application exit status: $?"
echo "--- application output ---"
cat "$anAppLog"
