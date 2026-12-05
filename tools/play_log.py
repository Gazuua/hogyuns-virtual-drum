"""연주 로그(logs/play-*.jsonl)를 읽어, 곡에 맞춰 친 것을 정리해 보여 준다.

    python -I tools/play_log.py                      # 가장 최근 로그의 가장 긴 연주
    python -I tools/play_log.py --list               # 로그에 든 연주(곡을 틀고 친 구간)들
    python -I tools/play_log.py --take 2             # --list의 번호로 고르기
    python -I tools/play_log.py --log logs/play-20261125-222109.jsonl

연주 하나 = 곡 하나를 틀어 둔 동안(track 줄부터 다음 track 줄까지) 곡 위치가 붙은 타격들.
박자는 프로그램의 연습 기록 화면이 잰다. 여기서는 무엇을 얼마나 쳤는지만 적는다.
"""
import argparse
import json
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read_takes(path: Path):
    """로그를 연주들로 나눈다. 곡을 새로 열 때만 나눈다.

    연습 기록 화면(src/app/PracticeLog.cpp)은 되감기와 게임 시작에서도 나누고 20타 미만을 버린다. 그래서 연주 수가 다를 수 있다.
    game 줄은 리듬 게임이 있던 때의 로그에만 있다. 그 게임에서 친 연주는 표시해 둔다.
    """
    takes = []
    current = None
    game = None

    for raw in path.read_text(encoding="utf-8").splitlines():
        if not raw.strip():
            continue

        line = json.loads(raw)
        event = line["e"]

        if event == "track":
            current = {"file": line.get("file", ""), "length": line.get("length", 0.0), "hits": [], "speeds": set(),
                       "game": None} if line.get("file") else None

            if current:
                takes.append(current)
        elif event == "game" and line.get("state") == "start":
            game = line

            if current and line.get("audio") == current["file"]:
                current["game"] = line
        elif event in ("play", "speed") and current:
            current["speeds"].add(line.get("speed", 1.0))
        elif event == "hit" and current and "song" in line:
            if game and current["game"] is None and game.get("audio") == current["file"]:
                current["game"] = game

            current["hits"].append(line)

    return [take for take in takes if take["hits"]]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--log", help="로그 파일. 주지 않으면 logs/의 가장 최근 것")
    parser.add_argument("--list", action="store_true", help="로그에 든 연주들만 보여 준다")
    parser.add_argument("--take", type=int, help="--list의 번호. 주지 않으면 타격이 가장 많은 연주")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    logs = sorted((ROOT / "logs").glob("play-*.jsonl"))
    path = Path(args.log) if args.log else (logs[-1] if logs else None)

    if path is None or not path.exists():
        raise SystemExit("로그가 없습니다 (logs/play-*.jsonl)")

    takes = read_takes(path)
    print(f"로그: {path.name}, 곡에 맞춰 친 연주 {len(takes)}개")

    for number, take in enumerate(takes, 1):
        songs = [hit["song"] for hit in take["hits"]]
        print(f"  {number}. {Path(take['file']).name}: 타격 {len(take['hits'])}개, 곡의 {min(songs):.1f} ~ {max(songs):.1f}초"
              + (", 리듬 게임" if take["game"] else ""))

    if args.list or not takes:
        return

    take = takes[args.take - 1] if args.take else max(takes, key=lambda item: len(item["hits"]))
    hits = take["hits"]
    songs = [hit["song"] for hit in hits]
    span = max(songs) - min(songs)

    print(f"\n[{Path(take['file']).name}] 곡 길이 {take['length']:.0f}초, 친 구간 {min(songs):.1f} ~ {max(songs):.1f}초, "
          f"타격 {len(hits)}개 (초당 {len(hits) / max(span, 1.0):.1f}개)")

    if take["speeds"] - {1.0}:
        print("  재생 속도:", ", ".join(f"{speed:.2f}" for speed in sorted(take["speeds"])))

    print("  친 방법:", ", ".join(f"{name} {count}" for name, count in Counter(hit["src"] for hit in hits).most_common()))
    print("  패드:", ", ".join(f"{name} {count}" for name, count in Counter(hit["pad"] for hit in hits).most_common()))
    keys = Counter(hit["key"] for hit in hits if "key" in hit)

    if keys:
        print("  키:", ", ".join(f"{name} {count}" for name, count in keys.most_common()))


if __name__ == "__main__":
    main()
