---
title: StMonitorsDump
section: 1
date: December 2026
---

# NAME

StMonitorsDump - dump monitor stereoscopic capabilities and EDID information.

# SYNOPSIS

**StMonitorsDump** [*options*]

# DESCRIPTION

**StMonitorsDump** is a helper utility listing available monitors with their
stereoscopic capabilities and EDID information. It can generate an HTML report.

# OPTIONS

**--help**
:   Show help.

**--setId=PNPID**
:   New PNPID to override in INF file.

**--in=FILE**
:   Filename for binary EDID dump to read.

**--out=FILE**
:   Filename for binary EDID dump to write.

**--genInf=FILE**
:   Filename for generation of driver INF file.

**--nohtml**
:   Do not create HTML report.

**--noopen**
:   Do not open generated HTML report.

# AUTHOR

Kirill Gavrilov Tartynskih \<kirill@sview.ru\>

# SEE ALSO

**sView**(1)
