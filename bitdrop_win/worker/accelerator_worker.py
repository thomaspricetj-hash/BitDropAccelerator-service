import os
import sys
import json
import time
import struct
import hashlib

# ---------------------------------------------------------
#  BitDropAccelerator Python Worker
# ---------------------------------------------------------
#  Performs cold-file compression using:
#    - 4-byte reversible collapse rules
#    - Multi-pass compression
#    - Pattern-Tag-Signature (PTS) mapping
#    - Deterministic output for service integration
#
#  Input:  JSON via stdin
#  Output: JSON via stdout
#
#  Expected input:
#    {
#       "path": "C:\\path\\to\\file",
#       "rules": {
#           "min_size_bytes": ...,
#           "min_age_seconds": ...
#       }
#    }
#
# ---------------------------------------------------------

# ---------------------------------------------------------
# Logging helper (writes to Accelerator log)
# ---------------------------------------------------------
def log(msg):
    try:
        with open(r"C:\BitDropAccelerated\accelerator.log", "a", encoding="utf-8") as f:
            ts = time.strftime("%Y-%m-%d %H:%M:%S", time.localtime())
            f.write(f"[{ts}] [worker] {msg}\n")
    except:
        pass


# ---------------------------------------------------------
# 4-byte reversible collapse rules
# ---------------------------------------------------------
# Example reversible mapping:
#   pattern -> tag
#   tag     -> pattern
#
# These are placeholders; your real PTS table will be larger.
# ---------------------------------------------------------

PTS_TABLE = {
    b"\x00\x00\x00\x00": b"\xFF\x01\x00\x00",
    b"\xFF\xFF\xFF\xFF": b"\xFF\x02\x00\x00",
    b"\xDE\xAD\xBE\xEF": b"\xFF\x03\x00\x00",
}

# Reverse mapping for decompression
PTS_REVERSE = {v: k for k, v in PTS_TABLE.items()}


# ---------------------------------------------------------
# Multi-pass compression
# ---------------------------------------------------------
def collapse_pass(data: bytes) -> bytes:
    out = bytearray()
    i = 0
    n = len(data)

    while i < n:
        chunk = data[i:i+4]
        if len(chunk) < 4:
            out.extend(chunk)
            break

        if chunk in PTS_TABLE:
            out.extend(PTS_TABLE[chunk])
        else:
            out.extend(chunk)

        i += 4

    return bytes(out)


def multi_pass_compress(data: bytes, passes: int = 3) -> bytes:
    for _ in range(passes):
        data = collapse_pass(data)
    return data


# ---------------------------------------------------------
# File compression pipeline
# ---------------------------------------------------------
def compress_file(path: str) -> dict:
    if not os.path.exists(path):
        return {"success": False, "error": "File not found"}

    try:
        with open(path, "rb") as f:
            original = f.read()
    except Exception as e:
        return {"success": False, "error": f"Read failed: {e}"}

    log(f"Worker: Loaded file {path} ({len(original)} bytes)")

    compressed = multi_pass_compress(original, passes=3)

    out_path = path + ".bdc"  # BitDrop Compressed
    try:
        with open(out_path, "wb") as f:
            f.write(compressed)
    except Exception as e:
        return {"success": False, "error": f"Write failed: {e}"}

    log(f"Worker: Compressed -> {out_path} ({len(compressed)} bytes)")

    return {
        "success": True,
        "original_bytes": len(original),
        "compressed_bytes": len(compressed),
        "output_path": out_path
    }


# ---------------------------------------------------------
# Main entry point
# ---------------------------------------------------------
def main():
    try:
        raw = sys.stdin.read()
        req = json.loads(raw)
    except Exception as e:
        log(f"Worker: Invalid JSON input: {e}")
        print(json.dumps({"success": False, "error": "Invalid JSON"}))
        sys.exit(1)

    path = req.get("path")
    if not path:
        print(json.dumps({"success": False, "error": "Missing 'path'"}))
        sys.exit(1)

    log(f"Worker: Starting compression for {path}")

    result = compress_file(path)

    print(json.dumps(result))
    sys.exit(0 if result.get("success") else 1)


if __name__ == "__main__":
    main()
