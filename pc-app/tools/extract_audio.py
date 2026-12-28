"""영상(.mp4/.webm/.mov/.m4v)의 소리를 같은 이름의 .wav 로 뽑아 둔다. 소리 크기도 맞춘다.

왜: 영상 플레이어(QMediaPlayer)에 소리를 붙이면 열고 닫을 때 앱 화면이 0.3~2.7초씩 멈춘다(실측).
같은 이름의 .wav 가 있으면 ClassReact 는 영상을 소리 없이 틀고, 소리는 지연이 짧은 효과음 방식으로
첫 프레임에 맞춰 재생한다. .wav 가 없는 영상은 예전처럼(느리게) 영상 속 소리로 재생된다.

소리 크기: 영상마다 볼륨이 제각각이라(실측 최대 17 dB 차이) .wav 를 모두 같은 크기로 맞춘다.
1단계로 ebur128 로 모노 소리의 크기(LUFS)를 재고, 2단계에서 -19 LUFS 가 되도록 볼륨을 올리거나 내린 뒤
리미터로 피크만 -1.5 dBFS 아래로 누른다(소리 모양은 그대로). loudnorm(linear)은 피크 여유가 없는
영상을 덜 키워서 2~3 dB 차이가 남았다(실측). 원본 영상 파일은 건드리지 않는다.

사용 (pc-app 폴더에서):
    python -m pip install imageio-ffmpeg     # 처음 한 번
    python tools/extract_audio.py            # media/ 아래 영상 중 .wav 가 없는 것만
    python tools/extract_audio.py --force    # 전부 다시
    python tools/extract_audio.py --no-norm  # 볼륨 맞추지 않고 원래 크기대로
새 영상을 media 폴더에 넣은 뒤에도 한 번 실행하면 된다.
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

VIDEO_EXT = {".mp4", ".webm", ".mov", ".m4v"}
# 모노 44.1kHz 16비트 (12초 ≈ 1MB). media/_sounds 와 같은 형식이어야 함:
# 처음 보는 형식의 소리를 틀 때마다 Windows 오디오 장치를 새로 여느라 앱이 ~1초 멈춘다(실측).
RATE = 44100
TARGET_LUFS = -19.0      # 모노 측정 기준 (지금 쓰는 효과음/영상 대부분이 이 근처)
LIMIT = 0.84             # ≈ -1.5 dBFS


def _run(cmd: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")


def _norm_filter(ffmpeg: str, video: Path) -> str | None:
    """1단계: 소리 크기(LUFS)를 재서 2단계용 필터(볼륨 + 리미터)를 만든다. 실패·무음이면 None."""
    r = _run([ffmpeg, "-hide_banner", "-i", str(video), "-vn", "-ac", "1", "-ar", str(RATE),
              "-af", "aformat=channel_layouts=mono," + "ebur128", "-f", "null", "-"])
    found = re.findall(r"I:\s+(-?[\d.]+) LUFS", r.stderr)
    if r.returncode != 0 or not found or float(found[-1]) < -60:
        return None
    gain = TARGET_LUFS - float(found[-1])
    # -ac 1 은 필터 뒤에 적용되므로 측정·보정 모두 필터 안에서 먼저 모노로 만든다
    # (안 그러면 스테레오로 재서 3 dB, 한쪽 채널만 있는 영상은 6 dB 어긋남 — 실측)
    return f"aformat=channel_layouts=mono,volume={gain:.2f}dB,alimiter=limit={LIMIT}:attack=5:release=50:level=false"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--media", default=str(Path(__file__).resolve().parent.parent / "media"))
    ap.add_argument("--force", action="store_true", help="이미 있는 .wav 도 다시 만들기")
    ap.add_argument("--no-norm", action="store_true", help="소리 크기를 맞추지 않기")
    args = ap.parse_args()
    try:
        import imageio_ffmpeg
    except ImportError:
        print("imageio-ffmpeg 가 필요합니다:  python -m pip install imageio-ffmpeg")
        return 1
    ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    media = Path(args.media)
    videos = sorted(p for p in media.rglob("*") if p.is_file() and p.suffix.lower() in VIDEO_EXT)
    made = skipped = silent = failed = 0
    for v in videos:
        wav = v.with_suffix(".wav")
        if not args.force and (wav.exists() or v.with_suffix(".mp3").exists()):
            skipped += 1
            continue
        af = [] if args.no_norm else ["-af", _norm_filter(ffmpeg, v) or "anull"]
        r = _run([ffmpeg, "-y", "-v", "error", "-i", str(v), "-vn", "-ac", "1", *af, "-ar", str(RATE),
                  "-c:a", "pcm_s16le", str(wav)])
        if r.returncode == 0 and wav.exists() and wav.stat().st_size > 1000:
            made += 1
        elif "does not contain any stream" in r.stderr or "matches no streams" in r.stderr:
            silent += 1  # 소리 없는 영상: .wav 없이 두면 됨
            wav.unlink(missing_ok=True)
        else:
            failed += 1
            wav.unlink(missing_ok=True)
            print(f"실패: {v.relative_to(media)}\n  {r.stderr.strip()[:300]}")
    print(f"영상 {len(videos)}개: 새로 만듦 {made}, 이미 있음 {skipped}, 소리 없음 {silent}, 실패 {failed}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
