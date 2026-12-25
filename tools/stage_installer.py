"""설치 파일에 넣을 것을 build/installer/app 에 모은다 (scripts/make-installer.ps1이 부른다).

    python -I tools/stage_installer.py <실행 파일> <모을 폴더> <버전>

- 킷은 모두 넣되 소리는 킷들이 지금 쓰는 것만 넣는다. 고를 수 있는 소리 목록도 거기에 맞춰 줄인다.
- 드럼 배치는 Naked Drums의 것을 모든 킷에 넣어, 킷을 바꿔도 자리가 그대로이게 한다.
- 저장소의 킷과 키 배열 파일은 읽기만 한다. 로그, 악보, 녹음, 반주는 넣지 않는다.
"""

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIRST_KIT = "Naked Drums"                               # 처음 켰을 때 고를 킷이자, 드럼 배치를 가져올 킷
FIRST_KEYMAP = "노페달_왼손키보드_오른손마우스"            # 처음 켰을 때 고를 키 배열
FIRST_GAIN = 1.82                                       # 처음 켰을 때의 전체 음량
KEYMAPS = [FIRST_KEYMAP, "default"]
SKIPPED_KITS = {"커스텀"}                                # 기본 킷 소리를 통째로 베낀 것이라 용량만 두 배가 된다
REPOSITORY = "https://github.com/Gazuua/hogyuns-virtual-drum"


def samples_of(value):
    """layers 안의 샘플 경로를 모두 꺼낸다."""
    if isinstance(value, str):
        if value.lower().endswith((".flac", ".wav", ".ogg")):
            yield value
    elif isinstance(value, dict):
        for item in value.values():
            yield from samples_of(item)
    elif isinstance(value, list):
        for item in value:
            yield from samples_of(item)


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes((json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))


def place(source, target):
    """같은 디스크면 복사 대신 이어 붙인다 (수백 MB라서)."""
    target.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.link(source, target)
    except OSError:
        shutil.copyfile(source, target)


def hash_of(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def remember_shipped(app, version):
    """나눠 주는 킷과 키 배열의 해시를 installer/shipped.txt에 덧붙인다. 설치 파일이 이것으로 사용자가 고친 파일을 가려낸다."""
    path = ROOT / "installer/shipped.txt"
    text = path.read_text(encoding="utf-8")

    for file in sorted(app.glob("kits/*/kit.json")) + sorted(app.glob("keymaps/*.json")):
        if (digest := hash_of(file)) not in text:
            text += f"{digest}  {version}  {file.relative_to(app).as_posix()}\n"

    path.write_bytes(text.encode("utf-8"))


def main():
    exe, app, version = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
    kits = {p.parent.name: json.loads(p.read_text(encoding="utf-8")) for p in sorted((ROOT / "kits").glob("*/kit.json")) if p.parent.name not in SKIPPED_KITS}

    def located(kit, sample):
        return Path(os.path.normpath(ROOT / "kits" / kit / sample))

    used = {located(name, s) for name, kit in kits.items() for pad in kit["pads"] for s in samples_of(pad.get("layers", []))}
    missing = [p for p in used if not p.is_file()]

    if missing:
        sys.exit(f"없는 샘플 {len(missing)}개: {missing[0]}")

    layout = {pad["id"]: {k: pad[k] for k in ("view", "fixedView") if k in pad} for pad in kits[FIRST_KIT]["pads"]}
    dropped = 0

    for name, kit in kits.items():
        for pad in kit["pads"]:
            if "sounds" in pad:
                kept = [s for s in pad["sounds"] if all(located(name, x) in used for x in samples_of(s.get("layers", [])))]
                dropped += len(pad["sounds"]) - len(kept)
                pad["sounds"] = kept

            if pad["id"] in layout:
                for key in ("view", "fixedView"):
                    pad.pop(key, None)

                pad.update(layout[pad["id"]])

        write_json(app / "kits" / name / "kit.json", kit)

    for sample in used:
        place(sample, app / sample.relative_to(ROOT))

    # 소리 묶음의 이름표: 파일 이름과 내용이 하나라도 바뀌면 달라진다. 같으면 업데이트가 소리를 다시 받지 않는다.
    listing = "".join(f"{p.relative_to(ROOT).as_posix()} {hash_of(p)}\n" for p in sorted(used))
    (app / "kits/sounds.id").write_bytes((hashlib.sha256(listing.encode("utf-8")).hexdigest()[:16] + "\n").encode("ascii"))

    shutil.copyfile(ROOT / "kits/default/CREDITS.txt", app / "kits/default/CREDITS.txt")
    shutil.copyfile(exe, app / "HogyunsVirtualDrum.exe")

    for name in KEYMAPS:
        (app / "keymaps").mkdir(exist_ok=True)
        shutil.copyfile(ROOT / "keymaps" / f"{name}.json", app / "keymaps" / f"{name}.json")

    remember_shipped(app, version)

    # 사용 설명서와 거기에 든 그림
    manual = (ROOT / "docs/manual.html").read_text(encoding="utf-8")
    (app / "docs").mkdir(exist_ok=True)
    (app / "docs/manual.html").write_bytes(manual.encode("utf-8"))

    for source in sorted(set(re.findall(r'src="([^":]+)"', manual))):
        picture = Path(os.path.normpath(ROOT / "docs" / source))
        place(picture, app / picture.relative_to(ROOT))

    commit = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    shutil.copyfile(ROOT / "LICENSE", app / "LICENSE.txt")
    notice = f"""Hogyun's Virtual Drum

키보드와 마우스로 치는 가상 드럼입니다. 사용법은 docs 폴더의 manual.html에 있습니다.

라이선스
- 프로그램: GNU AGPL v3 (LICENSE.txt). 소스: {REPOSITORY} (이 설치본은 {commit})
- 드럼 소리: CC0, CC BY, CC BY-SA. 만든 사람과 출처는 kits\\default\\CREDITS.txt에 있습니다.

들어 있지 않은 것
- 반주 화면의 [드럼 빼기]는 따로 설치하는 도구(7GB)가 있어야 합니다. 소스의 tools\\setup-demucs.ps1로 설치합니다.

녹음, 악보, 영상은 이 폴더 안에 저장됩니다. 프로그램을 제거해도 지워지지 않습니다.
"""
    (app / "읽어보기.txt").write_bytes(b"\xef\xbb\xbf" + notice.replace("\n", "\r\n").encode("utf-8"))
    write_json(app.parent / "settings.json", {"kit": FIRST_KIT, "keymap": FIRST_KEYMAP, "masterGain": FIRST_GAIN})

    total = sum(p.stat().st_size for p in app.rglob("*") if p.is_file())
    print(f"킷 {len(kits)}개, 샘플 {len(used)}개, 목록에서 뺀 소리 {dropped}개, 모두 {total / 1e6:.0f}MB")


if __name__ == "__main__":
    main()
