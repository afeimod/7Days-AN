import argparse
import json
import re
import struct
import zlib
from pathlib import Path


def u32(data, pos):
    return struct.unpack_from("<I", data, pos)[0]


def field(data, pos):
    kind = u32(data, pos)
    lo = u32(data, pos + 4)
    if lo & 0x80000000:
        hi = u32(data, pos + 8)
        head = 12
    else:
        hi = 0
        head = 8
    length = (lo & 0x7fffffff) | (hi << 31)
    end = pos + head + length
    padded = (end + 3) & ~3
    return kind, pos + head, end, padded


def field_notype(data, pos, kind):
    lo = u32(data, pos)
    if lo & 0x80000000:
        hi = u32(data, pos + 4)
        head = 8
    else:
        hi = 0
        head = 4
    length = (lo & 0x7fffffff) | (hi << 31)
    end = pos + head + length
    padded = (end + 3) & ~3
    return kind, pos + head, end, padded


def string(data, pos):
    kind, start, end, padded = field(data, pos)
    if kind != 1:
        raise ValueError(f"expected SISString at {pos}, got {kind}")
    return data[start:end].decode("utf-16le", errors="replace"), padded


def compressed(data, pos):
    kind, start, end, padded = field(data, pos)
    if kind != 3:
        raise ValueError(f"expected SISCompressed at {pos}, got {kind}")
    algorithm = u32(data, start)
    size = struct.unpack_from("<Q", data, start + 4)[0]
    packed = data[start + 12:end]
    if algorithm == 1:
        result = zlib.decompress(packed)
    elif algorithm == 0:
        result = packed
    else:
        raise ValueError(f"unsupported SIS compression algorithm {algorithm}")
    if len(result) != size:
        raise ValueError(f"SIS size mismatch: expected {size}, got {len(result)}")
    return result, padded


def parse_file_descriptions(controller):
    ctrl_kind, ctrl_start, ctrl_end, _ = field(controller, 0)
    if ctrl_kind != 13:
        raise ValueError(f"expected SISController, got {ctrl_kind}")
    pos = ctrl_start
    install = None
    while pos < ctrl_end:
        kind, _, _, next_pos = field(controller, pos)
        if kind == 28:
            install = pos
            break
        pos = next_pos
    if install is None:
        raise ValueError("SIS install block not found")

    _, ib_start, ib_end, _ = field(controller, install)
    kind, array_start, array_end, array_next = field(controller, ib_start)
    if kind != 2 or u32(controller, array_start) != 24:
        raise ValueError("install file list is not a SISFileDes array")
    pos = array_start + 4
    files = []
    while pos < array_end:
        kind, fd_start, fd_end, fd_next = field_notype(controller, pos, 24)
        target, p = string(controller, fd_start)
        mime, p = string(controller, p)
        kind, _, _, p2 = field(controller, p)
        if kind == 41:
            p = p2
        kind, hash_start, _, p = field(controller, p)
        if kind != 25:
            raise ValueError(f"expected SISHash, got {kind}")
        # SISHash contains algorithm (4 bytes) and SISBlob.
        _, blob_start, blob_end, _ = field(controller, hash_start + 4)
        hash_bytes = controller[blob_start:blob_end]
        op, op_op = struct.unpack_from("<II", controller, p)
        length, unpacked, data_index = struct.unpack_from("<QQI", controller, p + 8)
        files.append({
            "target": target,
            "mime": mime,
            "op": op,
            "op_flags": op_op,
            "length": length,
            "uncompressed_length": unpacked,
            "data_index": data_index,
            "hash_hex": hash_bytes.hex(),
        })
        pos = fd_next
    return files


def data_chunks(data, pos):
    kind, root_start, root_end, _ = field(data, pos)
    if kind != 30:
        raise ValueError(f"expected SISData, got {kind}")
    kind, arr_start, arr_end, _ = field(data, root_start)
    if kind != 2 or u32(data, arr_start) != 31:
        raise ValueError("SISDataUnit array not found")
    pos = arr_start + 4
    chunks = []
    while pos < arr_end:
        kind, unit_start, unit_end, unit_next = field_notype(data, pos, 31)
        kind, files_start, files_end, _ = field(data, unit_start)
        if kind != 2 or u32(data, files_start) != 32:
            raise ValueError("SISFileData array not found")
        fpos = files_start + 4
        while fpos < files_end:
            kind, fd_start, fd_end, fd_next = field_notype(data, fpos, 32)
            chunk, _ = compressed(data, fd_start)
            chunks.append(chunk)
            fpos = fd_next
        pos = unit_next
    return chunks


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("sisx", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    raw = args.sisx.read_bytes()
    if len(raw) < 16 or u32(raw, 0) != 0x10201A7A:
        raise SystemExit("Not a standard SIS/SISX package")
    kind, root_start, root_end, root_next = field(raw, 16)
    if kind != 12:
        raise SystemExit(f"Expected SISContents at offset 16, got {kind}")
    pos = root_start
    if u32(raw, pos) == 34:
        _, _, _, pos = field(raw, pos)
    if u32(raw, pos) == 35:
        _, _, _, pos = field(raw, pos)
    controller, pos = compressed(raw, pos)
    files = parse_file_descriptions(controller)
    # SISData follows SISContents and its compressed controller stream.
    kind, _, _, _ = field(raw, pos)
    data_pos = pos
    while kind in (34, 35):
        data_pos = field(raw, data_pos)[3]
        kind, _, _, _ = field(raw, data_pos)
    chunks = data_chunks(raw, data_pos)
    args.out.mkdir(parents=True, exist_ok=True)
    extracted = []
    for f in files:
        index = f["data_index"]
        if index >= len(chunks):
            f["extract_error"] = f"data index {index} outside {len(chunks)} chunks"
            continue
        payload = chunks[index]
        if f["op"] == 1:
            relative = re.sub(r"^[^:]+:", "", f["target"])
            target = args.out / relative.replace("\\", "/").lstrip("/")
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(payload)
            f["extracted_to"] = str(target)
            f["actual_size"] = len(payload)
            extracted.append(f["target"])
    (args.out / "sisx-manifest.json").write_text(
        json.dumps({"sisx": str(args.sisx), "files": files}, indent=2, ensure_ascii=False),
        encoding="utf-8",
    )
    print(f"controller entries: {len(files)}; data chunks: {len(chunks)}; extracted files: {len(extracted)}")
    for name in extracted:
        print(name)


if __name__ == "__main__":
    main()
