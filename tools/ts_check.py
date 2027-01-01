#!/usr/bin/env python3
"""Check continuity of MPEG-TS packet captures.

Usage: tools/ts_check.py FILE [FILE ...]

Raw HD60 captures start with a short non-TS lead-in. The checker finds the
first run of consecutive 188-byte sync bytes, then verifies every aligned TS
packet from there. Exit status is 0 only if every file has zero continuity
errors, 1 if any file has errors, and 2 on usage or I/O errors.
"""
import sys

TS_PACKET_SIZE = 188
TS_SYNC = 0x47
NULL_PID = 0x1FFF
SYNC_RUN = 5


def find_first_ts(data):
    """Return the offset of the first run of SYNC_RUN aligned sync bytes."""
    limit = len(data) - TS_PACKET_SIZE * (SYNC_RUN - 1)
    if limit <= 0:
        return None
    pos = 0
    while True:
        pos = data.find(bytes([TS_SYNC]), pos, limit)
        if pos < 0:
            return None
        if all(
            data[pos + i * TS_PACKET_SIZE] == TS_SYNC
            for i in range(1, SYNC_RUN)
        ):
            return pos
        pos += 1


def check_file(path):
    with open(path, "rb") as f:
        data = f.read()

    start = find_first_ts(data)
    if start is None:
        print(f"{path}: no aligned MPEG-TS sync run found")
        return False

    count = (len(data) - start) // TS_PACKET_SIZE
    trailing = len(data) - start - count * TS_PACKET_SIZE
    pid_counts = {}
    last_cc = {}
    discontinuities = []
    repeated_cc = 0
    missing_min = 0
    discontinuity_flags = 0
    sync_errors = 0

    for index in range(count):
        packet = data[start + index * TS_PACKET_SIZE:
                      start + (index + 1) * TS_PACKET_SIZE]
        if packet[0] != TS_SYNC:
            sync_errors += 1
            continue

        pid = ((packet[1] & 0x1F) << 8) | packet[2]
        pid_counts[pid] = pid_counts.get(pid, 0) + 1
        if pid == NULL_PID:
            continue

        afc = (packet[3] >> 4) & 0x03
        cc = packet[3] & 0x0F
        has_payload = afc in (1, 3)
        discontinuity = False
        if afc in (2, 3):
            adaptation_len = packet[4]
            if adaptation_len > 0:
                discontinuity = bool(packet[5] & 0x80)
                if discontinuity:
                    discontinuity_flags += 1

        if pid not in last_cc:
            last_cc[pid] = cc
            continue
        if not has_payload:
            if discontinuity:
                last_cc[pid] = cc
            continue

        expected = (last_cc[pid] + 1) & 0x0F
        if discontinuity:
            last_cc[pid] = cc
        elif cc == expected:
            last_cc[pid] = cc
        elif cc == last_cc[pid]:
            repeated_cc += 1
        else:
            gap = (cc - expected) & 0x0F
            missing_min += gap
            discontinuities.append((index, pid, gap))
            last_cc[pid] = cc

    continuity_errors = len(discontinuities) + repeated_cc + sync_errors
    result = "PASS" if continuity_errors == 0 else "FAIL"

    print(f"{path}: {result}")
    print(f"  size: {len(data)} bytes")
    print(f"  TS start offset: {start} (lead-in {start} bytes ignored)")
    print(f"  aligned TS packets: {count}; trailing {trailing} bytes ignored")
    print(
        "  PIDs: "
        + ", ".join(f"0x{pid:x}={n}" for pid, n in sorted(pid_counts.items()))
    )
    print(
        f"  continuity errors: {continuity_errors} "
        f"(discontinuities: {len(discontinuities)}, "
        f"repeated CC: {repeated_cc}, bad sync: {sync_errors})"
    )
    print(f"  minimum missing packets (CC mod 16): {missing_min}")
    print(f"  discontinuity indicators: {discontinuity_flags}")
    for index, pid, gap in discontinuities[:10]:
        print(
            f"    packet {index}: PID 0x{pid:x} gap mod 16 = {gap}"
        )
    if len(discontinuities) > 10:
        print(f"    ... and {len(discontinuities) - 10} more")

    return continuity_errors == 0


def main(argv):
    if len(argv) < 2:
        print("usage: tools/ts_check.py FILE [FILE ...]", file=sys.stderr)
        return 2

    passed = True
    for path in argv[1:]:
        try:
            if not check_file(path):
                passed = False
        except OSError as error:
            print(f"{path}: {error}", file=sys.stderr)
            return 2
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
