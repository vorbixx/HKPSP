"""Generate compact animation-frame collider metadata from the converted fcol evidence."""
import argparse
import csv
import json
import re
import sys
from pathlib import Path

# Attack children of enemies: every child named in include/contact_damage.hpp.
NAMES = set(re.findall(r"\|([^|=\"\\]+)=", (Path(__file__).resolve().parents[2] / "include/contact_damage.hpp").read_text(encoding="utf-8")))
def base(name): return re.sub(r" \(\d+\)$", "", name.split("<", 1)[0])
NAMES = {base(name) for name in NAMES} | {"Nightmare Spike"}

LOOKUP = r"""// The clip a beam's animator starts with by itself (playAutomatically): until a state plays another one its frames
// decide the hit area, not the box the scene was saved with.
inline const char* animationColliderStartClip(const char* object){
    for(const auto& row:animationColliderStarts){const auto n=std::strlen(row[0]);
        if(!std::strncmp(row[0],object,n)&&(!object[n]||(object[n]==' '&&object[n+1]=='(')))return row[1];}
    return nullptr;
}
// The clip's row, or null when no frame of the clip changes the collider (tk2dBaseSprite.UpdateCollider).
inline const AnimationColliderClipData* animationColliderClip(const char* object,const char* clip){
    // Copies in a scene are named "Dung Pillar (3)": the table has the plain name.
    std::size_t length=std::strlen(object);
    if(length>4&&object[length-1]==')')if(const char* open=std::strrchr(object,'(');open&&open>object+1&&open[-1]==' ')length=std::size_t(open-object)-1;
    for(std::uint32_t i=0;i<animationColliderClipCount;++i){const auto& row=animationColliderClips[i];
        if(row.count&&row.fps>0&&!std::strncmp(row.name,object,length)&&!row.name[length]&&!std::strcmp(row.clip,clip))return &row;}
    return nullptr;
}
inline const AnimationColliderData& animationColliderFrame(const AnimationColliderClipData& row,float elapsed){
    unsigned frame=elapsed>0?unsigned(elapsed*row.fps):0;const unsigned n=row.count,start=row.loopStart<n?row.loopStart:0;
    if(row.wrap==0)frame%=n;                                                          // Loop
    else if(row.wrap==1){if(frame>=n)frame=start+(frame-start)%(n-start);}            // LoopSection
    else if(row.wrap==3&&n>1){const unsigned span=2*(n-1);frame%=span;if(frame>=n)frame=span-frame;}  // PingPong
    else if(frame>=n)frame=n-1;
    // Type 0 (Unset) leaves the collider as the frame before it set it.
    while(frame>0&&animationColliderFrames[row.first+frame].type==0)--frame;
    return animationColliderFrames[row.first+frame];
}
}
"""

STEADY = ('Beam',)


def generate(tsv: Path, libraries: Path) -> str:
    rows = list(csv.reader(tsv.open(encoding="utf-8"), delimiter="\t"))
    wanted = {}
    for row in rows:
        if len(row) >= 8 and base(row[3]) in NAMES:
            wanted.setdefault(row[5], set()).add(int(row[6]))
    data = json.loads(libraries.read_text(encoding="utf-8"))
    clips = {}
    for asset, ids in sorted(wanted.items()):
        for asset_id in sorted(ids):
            for clip, fps, wrap, loop, frames in data.get(f"{asset}:{asset_id}", []):
                names = {base(r[3]) for r in rows if len(r) >= 8 and r[5] == asset and int(r[6]) == asset_id}
                for name in sorted(names & NAMES):
                    norm = []
                    for typ, shapes in frames:
                        if typ == 2 and shapes: norm.append((2, tuple(float(v) for v in shapes[0])))
                        elif typ > 2 and shapes: norm.append((3, tuple(tuple(float(v) for v in point) for point in shapes[0])))
                        else: norm.append((1 if typ == 1 else 0, ()))  # None switches the collider off, Unset leaves it
                    # A beam's hit area is made by its frames alone (the Crystal Guardian's Beam has no collider of its
                    # own; Beam Shoot hurts, Beam Antic and Beam End do not): keep its clips even when the area never changes.
                    if len(set(norm)) > 1 or name in STEADY and any(typ for typ, _ in norm):
                        key = (name, clip)
                        value = (float(fps), int(wrap), int(loop), norm)
                        if key in clips and clips[key] != value:
                            print(f"two different shapes for {key}: {asset}:{asset_id} not used", file=sys.stderr); continue
                        clips[key] = value
    values, frames, entries = [], [], []
    for (name, clip), (fps, wrap, loop, shapes) in sorted(clips.items()):
        first = len(frames)
        for typ, shape in shapes:
            if typ == 2: flat = tuple(float(v) for v in shape); count = 4
            elif typ == 3: flat = tuple(float(v) for point in shape for v in point); count = len(flat) // 2
            else: flat, count = (), 0
            frames.append((typ, count, len(values))); values.extend(flat)
        entries.append((name, clip, fps, wrap, loop, first, len(shapes)))
    out = ["#pragma once", "#include <cstdint>", "#include <cstring>", "namespace hk3ds {",
           "struct AnimationColliderData { std::uint8_t type; std::uint16_t count; std::uint32_t first; };",
           "struct AnimationColliderClipData { const char* name; const char* clip; float fps; std::uint8_t wrap; std::uint16_t loopStart; std::uint32_t first; std::uint16_t count; };",
           "static const float animationColliderValueData[] = {"]
    out += [f"    {v:.3f}f," for v in values]
    out += ["};", "static const AnimationColliderData animationColliderFrames[] = {"]
    out += [f"    {{{typ}, {count}, {first}}}," for typ, count, first in frames]
    out += ["};", "static const AnimationColliderClipData animationColliderClips[] = {"]
    out += [f'    {{"{name}", "{clip}", {fps:.3f}f, {wrap}, {loop}, {first}, {count}}},' for name, clip, fps, wrap, loop, first, count in entries]
    starts = sorted({(base(r[3]), data[f"{r[5]}:{r[6]}"][int(r[7])][0]) for r in rows
                     if len(r) >= 8 and base(r[3]) in STEADY and f"{r[5]}:{r[6]}" in data})
    out += ["};", "static const char* const animationColliderStarts[][2] = {"]
    out += [f'    {{"{name}", "{clip}"}},' for name, clip in starts]
    out += ["};", "static constexpr std::uint32_t animationColliderClipCount = sizeof(animationColliderClips)/sizeof(animationColliderClips[0]);", LOOKUP]
    return "\n".join(out)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tsv", type=Path, required=True)
    parser.add_argument("--libraries", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = generate(args.tsv, args.libraries)
    if args.check:
        actual = args.output.read_text(encoding="utf-8")
        print("animation collider table", "matches" if actual == text else "DIFFERS")
        return 0 if actual == text else 1
    args.output.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {args.output}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
