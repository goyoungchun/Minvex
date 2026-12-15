"""Compare fixed 640x360 camera and car sequences with frozen 2x captures."""
import json
from pathlib import Path
import sys
import numpy as np

W, H, N = 640, 360, 120
# Lens and front rim. Coordinates stay fixed for the entire orbit.
REGIONS = {"camera": (152, 98, 370, 285), "car": (290, 203, 423, 304)}
# Base on the display plinth and wheel on the road.
CONTACTS = {"camera": (312, 271, 465, 322), "car": (323, 280, 407, 308)}
codes = np.arange(256, dtype=np.float32) / 255
linear = np.where(codes <= .04045, codes / 12.92, ((codes + .055) / 1.055)**2.4)
weights = np.array([.2126, .7152, .0722], dtype=np.float32)


def read(path, name, scale):
    a = np.memmap(path / (name + ".rgba"), dtype="uint8", mode="r")
    return a.reshape(N, H*scale, W*scale, 4)


def gradient(y):
    return np.hypot(np.diff(y, axis=0)[:, :-1], np.diff(y, axis=1)[:-1, :])


def downsample(frame, rect):
    x, y, right, bottom = rect
    block = linear[frame[y*2:bottom*2, x*2:right*2, :3]]
    avg = block.reshape(bottom-y, 2, right-x, 2, 3).mean((1, 3))
    return 255*np.where(avg <= .0031308, 12.92*avg, 1.055*avg**(1/2.4)-.055) @ weights


def contact_offset(ref, frame, rect):
    x, y, right, bottom = rect
    area = frame[y-3:bottom+3, x-3:right+3, :3] @ weights
    h, w = ref.shape
    return min((np.mean(np.abs(ref-area[j:j+h, k:k+w])), np.hypot(j-3, k-3))
               for j in range(7) for k in range(7))[1]


def compare(root, name, candidates):
    reference = read(root / "reference", name, 2)
    x, y, right, bottom = REGIONS[name]
    views = [read(root / path, name, 1) for path in candidates]
    sums = np.zeros((len(views), 3))
    offsets = np.zeros(len(views))
    edges = darks = pairs = 0
    for i in range(N):
        ref = downsample(reference[i], REGIONS[name])
        contact = downsample(reference[i], CONTACTS[name])
        grad = gradient(ref)
        edge = grad >= 12
        dark = (ref[:-1, :-1] < 60) & (grad < 2)
        edges += edge.sum()
        darks += dark.sum()
        current = []
        if i:
            mask = edge | previous_edge
            pairs += mask.sum()
        for j, view in enumerate(views):
            offsets[j] = max(offsets[j], contact_offset(contact, view[i], CONTACTS[name]))
            frame = view[i, y:bottom, x:right, :3] @ weights
            diff = (frame - ref)[:-1, :-1]
            sums[j, 0] += np.abs(diff[dark]).sum()
            sums[j, 1] += gradient(frame)[edge].sum()
            if i:
                sums[j, 2] += np.abs((diff - previous[j])[mask]).sum()
            current.append(diff)
        previous, previous_edge = current, edge
    if not min(edges, darks, pairs):
        raise ValueError("Missing detail in reference")
    result = {}
    for j, mode in enumerate(candidates):
        result[mode] = dict(darkMae=sums[j, 0]/darks, contrast=sums[j, 1]/edges,
                            deltaMae=sums[j, 2]/pairs,
                            maxContactOffsetPx=offsets[j],
                            returnMax=int(np.max(np.abs(views[j][0].astype(int)-views[j][-1]))))
    return result


if __name__ == "__main__":
    if len(sys.argv) < 4:
        raise SystemExit("Expected root, baseline subdirectory and one or more candidates")
    root, modes = Path(sys.argv[1]), sys.argv[2:]
    if len(set(modes)) != len(modes) or "reference" in modes:
        raise SystemExit("Use distinct capture directories and reserve reference for the 2x input")
    results = {k: compare(root, k, modes) for k in REGIONS}
    for scene in results.values():
        before, after = scene[modes[0]], scene[modes[-1]]
        if not min(before["darkMae"], before["contrast"], before["deltaMae"]) > 0:
            raise ValueError("Invalid baseline")
        after["darkReduction"] = 1 - after["darkMae"]/before["darkMae"]
        after["deltaReduction"] = 1 - after["deltaMae"]/before["deltaMae"]
        after["contrastRatio"] = after["contrast"]/before["contrast"]
        after["passed"] = bool(after["darkReduction"] >= .30 and after["deltaReduction"] >= .20
                               and after["contrastRatio"] >= .95 and after["maxContactOffsetPx"] <= 1)
    print(json.dumps(results, indent=2, allow_nan=False))
    sys.exit(0 if all(s[modes[-1]]["passed"] for s in results.values()) else 1)
