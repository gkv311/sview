#!/usr/bin/env python3
# Normalizes zip entry timestamps (DOS time/date fields) in-place to make APK builds reproducible.
# The patch is a fixed-size binary rewrite, so jar v1 signature (signs entry contents, not metadata) and zipalign output are unaffected.
# Usage: fixApkTimestamps.py <zip-file> <unix-epoch>

import struct
import sys
import time

EOCD_SIG = 0x06054B50  # PK\x05\x06
CDH_SIG  = 0x02014B50  # PK\x02\x01
LFH_SIG  = 0x04034B50  # PK\x03\x04


def toDosDateTime(theEpoch):
    aTm = time.gmtime(theEpoch)
    aYear = max(aTm.tm_year, 1980)
    aDate = ((aYear - 1980) << 9) | (aTm.tm_mon << 5) | aTm.tm_mday
    aTime = (aTm.tm_hour << 11) | (aTm.tm_min << 5) | (aTm.tm_sec // 2)
    return aDate, aTime


def main(argv):
    if len(argv) != 3:
        sys.stderr.write('Usage: fixApkTimestamps.py <zip-file> <unix-epoch>\n')
        return 1
    aPath = argv[1]
    aDate, aTime = toDosDateTime(int(argv[2]))

    with open(aPath, 'rb') as aFile:
        aBuf = bytearray(aFile.read())

    # locate end of central directory record (APK has no trailing comment)
    aEocdPos = aBuf.rfind(struct.pack('<I', EOCD_SIG))
    if aEocdPos < 0:
        sys.stderr.write('fixApkTimestamps: EOCD record not found\n')
        return 1
    aCdSize = struct.unpack_from('<I', aBuf, aEocdPos + 12)[0]
    aCdPos = struct.unpack_from('<I', aBuf, aEocdPos + 16)[0]

    # patch each central directory entry and its linked local file header
    aPos = aCdPos
    aCdEnd = aCdPos + aCdSize
    aNbPatched = 0
    while aPos + 46 <= aCdEnd:
        if struct.unpack_from('<I', aBuf, aPos)[0] != CDH_SIG:
            sys.stderr.write('fixApkTimestamps: unexpected central directory entry at ' + str(aPos) + '\n')
            return 1
        struct.pack_into('<H', aBuf, aPos + 12, aTime)
        struct.pack_into('<H', aBuf, aPos + 14, aDate)
        aLfhPos = struct.unpack_from('<I', aBuf, aPos + 42)[0]
        if struct.unpack_from('<I', aBuf, aLfhPos)[0] != LFH_SIG:
            sys.stderr.write('fixApkTimestamps: unexpected local file header at ' + str(aLfhPos) + '\n')
            return 1
        struct.pack_into('<H', aBuf, aLfhPos + 10, aTime)
        struct.pack_into('<H', aBuf, aLfhPos + 12, aDate)
        aNbPatched += 1
        aNameLen = struct.unpack_from('<H', aBuf, aPos + 28)[0]
        aExtraLen = struct.unpack_from('<H', aBuf, aPos + 30)[0]
        aCommLen = struct.unpack_from('<H', aBuf, aPos + 32)[0]
        aPos += 46 + aNameLen + aExtraLen + aCommLen

    with open(aPath, 'wb') as aFile:
        aFile.write(aBuf)
    sys.stdout.write('fixApkTimestamps: normalized timestamps of %d entries\n' % (aNbPatched))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
