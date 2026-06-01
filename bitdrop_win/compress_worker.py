#!/usr/bin/env python3
import sys
import json
import os
import traceback

from syntheticmind.compression.bpcx_ultra import BPCXUltraCompressor

def main():
    if len(sys.argv) < 2:
        print(json.dumps({"error": "no input file"}))
        return

    input_path = sys.argv[1]

    if not os.path.isfile(input_path):
        print(json.dumps({"error": "file not found", "path": input_path}))
        return

    try:
        with open(input_path, "rb") as f:
            data = f.read()

        compressor = BPCXUltraCompressor(
            max_chunk_size=256 * 1024,
            mode="lossless",
            use_bloom=True,
            use_lz4=True,
            enable_parallel=True,
            helper_manager=None,
            force_lossless=True,
        )

        result = compressor.compress(data)

        compressed_path = input_path + ".bpcx"
        with open(compressed_path, "wb") as f:
            f.write(result["blob"])

        meta = {
            "input_path": input_path,
            "compressed_path": compressed_path,
            "orig_size": len(data),
            "compressed_size": len(result["blob"]),
            "blocks": result.get("block_metas", []),
            "chunks": result.get("chunk_metas", []),
            "engine": "BPCXUltra",
        }

        print(json.dumps(meta))

    except Exception as e:
        print(json.dumps({
            "error": str(e),
            "trace": traceback.format_exc()
        }))

if __name__ == "__main__":
    main()
