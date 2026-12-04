#!/usr/bin/env python3
"""
startup.tjs が表示する Effekseer のサンプルエフェクト (Laser01) を data/samples/ へ取得する。

素材はこのリポジトリには入れず、Effekseer の公式リポジトリ
(https://github.com/effekseer/Effekseer の Examples/Resources/) から固定コミットで取ってくる。
Effekseer は MIT License (Copyright (c) 2011 Effekseer Project。README.md の「動作確認」節を参照)。

    python fetch_samples.py          # Laser01.efkefc とテクスチャ 3 枚 (約 28KB)
    python fetch_samples.py --list   # 一覧だけ表示

取得後は data/ を指定して本体を起動すれば表示される (startup.tjs が samples/ を最初に探す):

    krkrz64 <data>

Python 3 の標準ライブラリだけで動く (Windows / macOS / Linux)。
"""

import argparse
import hashlib
import os
import sys
import urllib.request

COMMIT = "b5700082b49bc5f919610880dafddc90211a9a4e"
BASE = "https://raw.githubusercontent.com/effekseer/Effekseer/" + COMMIT + "/Examples/Resources/"
# 画像は Git LFS に入っているので、raw ではなく LFS の実体の配布元から取る
BASE_LFS = "https://media.githubusercontent.com/media/effekseer/Effekseer/" + COMMIT + "/Examples/Resources/"

# (取得元の Examples/Resources/ 以下のパス = samples/ 以下の置き場所, 大きさ, sha256)
# .png は LFS (BASE_LFS) から、それ以外は BASE から取る
# テクスチャはエフェクトファイルからの相対パス (Texture/) で読まれるので、同じ構成で置く
FILES = [
    ("Laser01.efkefc", 8308, "d668a9171e36d8dda8d178f518605d4a116f1a62835d3d01cac37fac2180dcea"),
    ("Texture/LaserMain01.png", 5479, "24aa7b424c85e9f718424906f8978a8d5ae6956baa2f73676b426b0720f7c49c"),
    ("Texture/Particle01.png", 7082, "b1346d2bfafa6e783661453680b282edc6bc0e0b85711414b9914aac03a3a881"),
    ("Texture/Particle02.png", 7230, "3734dfdba425f96ce5aca1f6682b572a85f73c799a6a615cd5978e16fc3c6e07"),
]


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def is_ok(path, size, digest):
    return os.path.isfile(path) and os.path.getsize(path) == size and sha256_of(path) == digest


def fetch(name, size, digest, outdir):
    path = os.path.join(outdir, *name.split("/"))
    if is_ok(path, size, digest):
        print("ok      " + name)
        return True
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".part"
    print("fetch   " + name + " (" + str(size // 1024) + " KB)")
    try:
        base = BASE_LFS if name.endswith(".png") else BASE
        with urllib.request.urlopen(base + name) as r, open(tmp, "wb") as f:
            while True:
                chunk = r.read(1 << 20)
                if not chunk:
                    break
                f.write(chunk)
    except Exception as e:
        print("  失敗: " + str(e))
        if os.path.exists(tmp):
            os.remove(tmp)
        return False
    if not is_ok(tmp, size, digest):
        print("  失敗: 大きさか sha256 が一致しない")
        os.remove(tmp)
        return False
    os.replace(tmp, path)
    return True


def main():
    # パイプやファイルへ出すときは UTF-8 にする (コンソールへは Python が正しく出す)
    if not sys.stdout.isatty() and hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Effekseer のサンプルエフェクトを data/samples/ へ取得する")
    ap.add_argument("--list", action="store_true", help="一覧だけ表示する")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "samples"),
                    help="出力先 (既定: このスクリプトの隣の samples/)")
    args = ap.parse_args()

    if args.list:
        for name, size, _ in FILES:
            print(name + " (" + str(size // 1024) + " KB)")
        print("(取得元: " + BASE + ")")
        return 0

    ok = True
    for name, size, digest in FILES:
        ok = fetch(name, size, digest, args.out) and ok
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
