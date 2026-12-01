"""영상(.mp4/.webm/.mov/.m4v)의 소리를 같은 이름의 .wav 로 뽑아 둔다.

왜: 영상 플레이어(QMediaPlayer)에 소리를 붙이면 열고 닫을 때 앱 화면이 0.3~2.7초씩 멈춘다(실측).
같은 이름의 .wav 가 있으면 ClassReact 는 영상을 소리 없이 틀고, 소리는 지연이 짧은 효과음 방식으로
첫 프레임에 맞춰 재생한다. .wav 가 없는 영상은 예전처럼(느리게) 영상 속 소리로 재생된다.

사용 (pc-app 폴더에서):
    python -m pip install imageio-ffmpeg     # 처음 한 번
    python tools/extract_audio.py            # media/ 아래 영상 중 .wav 가 없는 것만
    python tools/extract_audio.py --force    # 전부 다시
새 영상을 media 폴더에 넣은 뒤에도 한 번 실행하면 된다.
"""
from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

VIDEO_EXT = {".mp4", ".webm", ".mov", ".m4v"}
# 모노 44.1kHz 16비트 (12초 ≈ 1MB). media/_sounds 와 같은 형식이어야 함:
# 처음 보는 형식의 소리를 틀 때마다 Windows 오디오 장치를 새로 여느라 앱이 ~1초 멈춘다(실측).
RATE = 44100


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--media", default=str(Path(__file__).resolve().parent.parent / "media"))
    ap.add_argument("--force", action="store_true", help="이미 있는 .wav 도 다시 만들기")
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
        r = subprocess.run([ffmpeg, "-y", "-v", "error", "-i", str(v), "-vn", "-ac", "1", "-ar", str(RATE),
                            "-c:a", "pcm_s16le", str(wav)], capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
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
