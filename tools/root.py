from pathlib import Path
import os, re, struct, sys

# Read the actual kernel filesystem limit, not a stale host constant.
def kernel_constant(path, name):
    values = re.findall(r'^\s*#\s*define[ \t]+' + re.escape(name)
                        + r'[ \t]+(0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*[ \t]*$',
                        path.read_text(), re.M)
    if len(values) != 1:
        raise ValueError(f"cannot determine kernel constant {name} in {path}")
    return int(values[0], 0)

max_file = kernel_constant(Path("kernel/fs.c"), "PAGES") * kernel_constant(Path("kernel/k.h"), "PAGE")
if not 0 < max_file <= 0x7fffffff:
    raise ValueError(f"invalid kernel file limit: {max_file}")

dest = Path(sys.argv[1])
bins = [Path(p) for p in sys.argv[2:]]
if not bins:
    raise SystemExit("root image requires an explicit executable manifest")
entries = [("/bin/" + p.name, p) for p in bins]
entries += [("/" + p.relative_to("root").as_posix(), p)
            for p in Path("root").rglob("*") if p.is_file()]
seen = set()
tmp = dest.with_suffix(".new")
with tmp.open("wb") as f:
    for name,p in sorted(entries):
        data = p.read_bytes()
        encoded = name.encode()
        if name in seen:
            raise ValueError(f"duplicate root entry: {name}")
        if len(encoded) >= 64:
            raise ValueError(f"root path too long: {name} ({len(encoded)} bytes)")
        if len(data) > max_file:
            raise ValueError(f"root entry too large: {name} ({len(data)} bytes; kernel limit {max_file})")
        seen.add(name)
        f.write(struct.pack("<I64s",len(data),encoded)+data)
os.replace(tmp,dest)
