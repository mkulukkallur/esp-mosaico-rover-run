"""Generate Mosaico Ideas store assets for Rover Run.

    python tools/gen_store.py --font <NotoSansSC-Regular.ttf> [--utils <esp-mosaico-utils>]
                              [--title-frame A.png --play-frame B.png]

Writes store/icon.png (512x512 pixel art from the game's own sprites) and the
prebuilt Idea-grid presentations store/device/<locale>/{display.json,title.mif,
body.mif,icon.png} through Espressif's shared.ideas generator. That generator
shapes text with libraqm; on Windows (no libraqm) a FreeType-only shaper with
kerning is swapped in, which is exact for the Latin and Chinese text used here.
With --title-frame/--play-frame it also composes preview.png (984x480) from two
480x480 screenshots (simulator or `mosaico.py iris screenshot`).

Requires Pillow and freetype-py. The font must cover the Chinese text; Noto Sans
SC (SIL OFL 1.1, license in store/OFL-NotoSansSC.txt) is used for releases.
"""
import argparse
import random
import sys
from pathlib import Path

import freetype
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent

TEXTS = {
    "en": ("Rover Run",
           "An original endless runner: a desert rover races across the dunes. "
           "Tap to jump, hold to jump higher, touch the ground to duck. Leap rocks, "
           "dodge drones and ride from day into night."),
    "zh-CN": ("漫游车快跑",
              "原创无尽跑酷游戏：沙漠漫游车在沙丘间飞驰。"
              "轻点跳跃，按住跳得更高，触碰地面即可俯身。跃过岩石，躲开无人机，从白昼跑到星夜。"),
}

# Same sprites and palettes as components/app_game_runtime/game_view.c (day).
INK, ORANGE, SKY, LENS = (88, 64, 46), (232, 120, 44), (247, 238, 218), (60, 190, 230)
ROVER = ["........aaaa....", "........adda....", "........aaaa....", ".........aa.....",
         ".b.......aa.....", ".b.......aa.....", "aaaaaaaaaaaaaaa.", "abbbbbbbbbbbbba.",
         "aaaaaaaaaaaaaaaa", ".aaaaaaaaaaaaaa.", "..a....a....a...", ".aaaa.aaaa.aaaa.",
         ".acaa.acaa.acaa.", ".aaaa.aaaa.aaaa."]
ROVER_PAL = {"a": INK, "b": ORANGE, "c": SKY, "d": LENS}
BOULDER = ["....aaaa....", "...aaaaaa...", "..aabaaaaa..", "..abbaaaaa..", ".aabaaaaaaa.",
           ".abaaaacaaa.", ".abaaaacaaaa", "aabaaaaaaaaa", "abaaaaaaacaa", "abaaaaaaacaa",
           "aaaaaaaaaaaa", "aaaacaaaaaaa", "aaaaaaaaaaaa", "aaaaaaaaaaaa"]
ROCK_PAL = {"a": (160, 116, 82), "b": (205, 160, 118), "c": (96, 66, 44)}
DRONE = ["aaaa......aaaa", "..a........a..", "..aaaaaaaaaa..", ".aabbbbbbbbaa.",
         ".aabdbbbbdbaa.", "..aaaaaaaaaa..", "....a....a....", "...aa....aa..."]
DRONE_PAL = {"a": INK, "b": (228, 205, 170), "d": (255, 70, 70)}


def blit(d, rows, pal, x0, y0, scale):
    for r, row in enumerate(rows):
        for c, ch in enumerate(row):
            if ch in pal:
                d.rectangle([x0 + c * scale, y0 + r * scale,
                             x0 + (c + 1) * scale - 1, y0 + (r + 1) * scale - 1], fill=pal[ch])


def draw_icon(path, size=512):
    """The rover leaping a boulder at sunset over desert mesas, a drone overhead."""
    img = Image.new("RGBA", (size, size), SKY + (255,))
    d = ImageDraw.Draw(img)
    d.ellipse([352, 52, 452, 152], fill=(255, 196, 90))
    ground = 420
    rng = random.Random(3)
    x = 0
    while x < size:
        w, h = rng.randrange(60, 130), rng.randrange(50, 150)
        d.rectangle([x, ground - h + 20, x + w, ground], fill=(228, 205, 170))
        d.rectangle([x + 14, ground - h, x + w - 14, ground - h + 20], fill=(228, 205, 170))
        x += w + rng.randrange(0, 30)
    d.rectangle([0, ground, size, size], fill=(238, 222, 192))
    d.rectangle([0, ground, size, ground + 5], fill=INK)
    for _ in range(26):
        px, py = rng.randrange(size), rng.randrange(ground + 14, size - 10)
        d.rectangle([px, py, px + 7, py + 5], fill=INK)
    blit(d, BOULDER, ROCK_PAL, 300, ground - 14 * 9, 9)
    blit(d, ROVER, ROVER_PAL, 40, 150, 12)
    blit(d, DRONE, DRONE_PAL, 236, 64, 5)
    for i, (dx, dy) in enumerate([(30, 330), (60, 360), (14, 375), (90, 392)]):
        s = 14 - i * 2
        d.rectangle([dx, dy, dx + s, dy + s], fill=(214, 184, 144))
    img.save(path)


def compose_preview(title_frame, play_frame, path):
    out = Image.new("RGB", (984, 480), (88, 64, 46))
    out.paste(Image.open(title_frame).convert("RGB").resize((480, 480)), (0, 0))
    out.paste(Image.open(play_frame).convert("RGB").resize((480, 480)), (504, 0))
    out.save(path)


def install_freetype_shaper(ideas_font):
    def _init(self, path, pixels, locale):
        self.face = freetype.Face(str(path))
        self.face.set_pixel_sizes(0, pixels)
        self.pixels, self.locale = pixels, locale
        self.bitmaps = {}
        self.line_height = (self.face.size.height + 63) // 64
        self.ascender = (self.face.size.ascender + 63) // 64

    def _shape(self, text, direction=0):
        """(glyph index, x in 26.6, y, cluster byte offset) per character, left to right."""
        if not text:
            return [], 0, 0
        out, x, prev, offset = [], 0, 0, 0
        for ch in text:
            gid = self.face.get_char_index(ord(ch))
            if not gid:
                raise ValueError(f"The font does not cover {ch!r}")
            if prev:
                x += self.face.get_kerning(prev, gid).x
            out.append((gid, x, 0, offset))
            self.face.load_glyph(gid, freetype.FT_LOAD_DEFAULT)
            x += self.face.glyph.advance.x
            prev, offset = gid, offset + len(ch.encode("utf-8"))
        return out, 0, x

    ideas_font.Font.__init__ = _init
    ideas_font.Font.shape = _shape


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", required=True, type=Path)
    ap.add_argument("--utils", type=Path, default=ROOT / ".." / ".." / "submodule" / "esp-mosaico-utils")
    ap.add_argument("--title-frame", type=Path)
    ap.add_argument("--play-frame", type=Path)
    args = ap.parse_args()

    sys.path.insert(0, str(args.utils.resolve()))
    from shared.ideas import font as ideas_font
    from shared.ideas import generate_resources
    install_freetype_shaper(ideas_font)

    store = ROOT / "store"
    store.mkdir(exist_ok=True)
    icon = store / "icon.png"
    draw_icon(icon)
    if args.title_frame and args.play_frame:
        compose_preview(args.title_frame, args.play_frame, ROOT / "preview.png")
    for locale, (name, desc) in TEXTS.items():
        res = generate_resources(name=name, description=desc, locale=locale, font=args.font, icon=icon)
        d = store / "device" / locale
        d.mkdir(parents=True, exist_ok=True)
        for f in d.iterdir():
            f.unlink()
        for fname, data in res.items():
            (d / fname).write_bytes(data)
        print(locale, {k: len(v) for k, v in res.items()})


if __name__ == "__main__":
    main()
