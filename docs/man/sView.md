---
title: sView
section: 1
date: December 2026
---

# NAME

sView - stereoscopic image viewer and movie player.

# SYNOPSIS

**sView** [*options*] [*file*]

# DESCRIPTION

**sView** is a stereoscopic image viewer and movie player.
It relies on OpenGL for rendering, OpenAL for sound output and FFmpeg for decoding.

# OPTIONS

**--fullscreen**
:   Open fullscreen.

**--toShowMenu=off**
:   Hide main menu.

**--toShowTopbar**
:   Hide top toolbar.

**--monitorId=ID**
:   Open window on specified monitor.

**--windowLeft=L**
:   Window left position.

**--windowTop=T**
:   Window top position.

**--windowWidth=WL**
:   Window width.

**--windowHeight=H**
:   Window height.

**--slideshow**
:   Start image slideshow.

**--last**
:   Open last file.

**--paused**
:   Open file in paused state.

**--seek=SECONDS**
:   Seek to specified position.

**--in=image,video**
:   Application layout to open (predefined values: image, video, diag).

**--left=PATH**
:   Specify source for left stereoscopic view.

**--right=PATH**
:   Specify source for right stereoscopic view.

**--out=RENDERER**
:   Stereoscopic output module (auto, StOutAnaglyph, StOutDual,...).

**--viewMode=MODE**
:   View mode (flat, sphere).

**--srcFormat=FORMAT**
:   Setup stereoscopic format of input file (auto, mono, crossEyed,
:   parallelPair, overUnderRL, overUnderLR, interlaceRow, frameSequential).

**--avlog=LEVEL**
:   Specify log level for FFmpeg library (0: off, 1: on, 2: verbose).

# AUTHOR

Kirill Gavrilov Tartynskih \<kirill@sview.ru\>

# SEE ALSO

**StMonitorsDump**(1)
