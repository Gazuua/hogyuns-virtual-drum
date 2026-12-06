"""SVG 그림으로 Windows 아이콘(.ico)을 만든다.

    python -I tools/make_icon.py                       # assets/icon*.svg -> assets/icon.ico, icon.png
    python -I tools/make_icon.py --svg a.svg --small a-small.svg --out a.ico --png a.png [--sizes-dir <폴더>]

큰 그림(icon.svg)은 40px 이상, 덜어 낸 그림(icon-small.svg)은 32px 이하에 쓴다.
그 크기 전용 그림(icon-24.svg처럼 <이름>-<크기>.svg)이 있으면 그 크기에는 그것을 쓴다.
SVG는 Edge(없으면 Chrome)를 창 없이 띄워 1024px로 그리고, ffmpeg로 줄인다. 둘 다 있어야 한다.
그림은 tools/icon_art.py가 만든다.
"""
import argparse
import pathlib
import shutil
import struct
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
SIZES = (16, 20, 24, 32, 40, 48, 64, 256)
SMALL_UP_TO = 32
RENDER = 1024
BROWSERS = (r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Google\Chrome\Application\chrome.exe")


def browser():
    for path in BROWSERS:
        if pathlib.Path(path).exists():
            return path
    sys.exit("Edge나 Chrome이 있어야 SVG를 그릴 수 있다")


def render(svg, png, work):
    """SVG를 투명 바탕의 1024px PNG로."""
    page = work / (svg.stem + ".html")
    page.write_bytes(('<!doctype html><body style="margin:0;background:transparent">'
                      f'<img src="{svg.resolve().as_uri()}" width="{RENDER}" height="{RENDER}" style="display:block"></body>').encode("utf-8"))
    subprocess.run([browser(), "--headless", "--disable-gpu", "--hide-scrollbars", "--no-first-run", "--force-device-scale-factor=1",
                    f"--user-data-dir={work / 'profile'}", f"--window-size={RENDER},{RENDER}", "--default-background-color=00000000",
                    f"--screenshot={png}", page.resolve().as_uri()], check=False, capture_output=True)
    # 브라우저는 일을 다른 프로세스에 넘기고 먼저 끝나기도 한다. 파일이 다 쓰일 때까지 기다린다.
    last = -1
    for _ in range(150):
        size = png.stat().st_size if png.exists() else 0
        if size > 0 and size == last:
            return
        last = size
        time.sleep(0.2)
    sys.exit(f"cannot render {svg}")


def scaled(png, size, pix_fmt="bgra", codec=("-f", "rawvideo")):
    """알파를 곱해 둔 채로 줄인다 (그러지 않으면 가장자리가 검게 번진다)."""
    chain = f"format=gbrap,premultiply=inplace=1,scale={size}:{size}:flags=area,unpremultiply=inplace=1,format={pix_fmt}"
    done = subprocess.run(["ffmpeg", "-v", "error", "-i", str(png), "-vf", chain, "-frames:v", "1", *codec, "-"], check=True, capture_output=True)
    return done.stdout


def bmp_entry(bgra, size):
    """아이콘 안의 32비트 비트맵: 머리, 아래 줄부터 화소, 1비트 마스크."""
    rows = [bgra[y * size * 4:(y + 1) * size * 4] for y in range(size)]
    pixels = b"".join(reversed(rows))
    stride = ((size + 31) // 32) * 4
    mask = bytearray()
    for row in reversed(rows):
        bits = bytearray(stride)
        for x in range(size):
            if row[x * 4 + 3] == 0:
                bits[x // 8] |= 0x80 >> (x % 8)
        mask += bits
    head = struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, len(pixels) + len(mask), 0, 0, 0, 0)
    return head + pixels + bytes(mask)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--svg", type=pathlib.Path, default=ROOT / "assets" / "icon.svg")
    ap.add_argument("--small", type=pathlib.Path, default=None)
    ap.add_argument("--out", type=pathlib.Path, default=None)
    ap.add_argument("--png", type=pathlib.Path, default=None, help="256px PNG도 따로 낸다")
    ap.add_argument("--sizes-dir", type=pathlib.Path, default=None, help="크기별 PNG를 이 폴더에 낸다 (눈으로 볼 때)")
    ap.add_argument("--work", type=pathlib.Path, default=ROOT / "build" / "icon-work", help="잠깐 쓰는 폴더")
    args = ap.parse_args()
    small = args.small or args.svg.with_name(args.svg.stem + "-small.svg")
    out = args.out or args.svg.with_suffix(".ico")
    if not shutil.which("ffmpeg"):
        sys.exit("ffmpeg가 있어야 한다")

    # 파이썬의 임시 폴더(mkdtemp)는 만든 사람만 읽게 잠겨 있어 브라우저가 못 읽는다. 보통 폴더를 쓴다.
    work = args.work
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    try:
        rendered = {}

        def source_for(size):
            """그 크기에 쓸 그림을 1024px로 그린 PNG. 같은 SVG는 한 번만 그린다."""
            svg = args.svg.with_name(f"{args.svg.stem}-{size}.svg")
            if not svg.exists():
                svg = small if size <= SMALL_UP_TO and small.exists() else args.svg
            if svg not in rendered:
                rendered[svg] = work / f"render-{len(rendered)}.png"
                render(svg, rendered[svg], work)
            return rendered[svg]

        entries = []
        for size in SIZES:
            source = source_for(size)
            png = scaled(source, size, "rgba", ("-c:v", "png", "-f", "image2pipe"))
            data = png if size >= 256 else bmp_entry(scaled(source, size), size)
            entries.append((size, data))
            if args.sizes_dir:
                args.sizes_dir.mkdir(parents=True, exist_ok=True)
                (args.sizes_dir / f"{args.svg.stem}-{size}.png").write_bytes(png)
            if size == 256:
                (args.png or out.with_suffix(".png")).write_bytes(png)
    finally:
        shutil.rmtree(work, ignore_errors=True)

    blob = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    for size, data in entries:
        blob += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    out.write_bytes(blob + b"".join(data for _, data in entries))
    print(f"{out} ({len(entries)} sizes, {out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
