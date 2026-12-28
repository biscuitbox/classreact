움짤 넣는 방법
==============
media/<시즌>/<반응id>/ 폴더에 GIF·WebP·PNG·JPG 또는 소리 있는 영상(MP4·WebM·MOV)을 넣으면 끝입니다. (앱 재시작 필요 없음)
- 영상은 소리와 함께 끝까지 재생되고(최대 video_max_seconds, 기본 15초) 끝나면 사라집니다.

- 같은 이름의 효과음(.wav 또는 .mp3)을 넣으면 그 움짤과 함께 나옵니다. (예: wow1.gif + wow1.mp3)
- 짝이 없는 효과음은 그 반응에서 랜덤으로 재생됩니다. (correct, good_question 같은 '자막형' 반응용)
- .wav 와 .mp3 가 같은 이름으로 둘 다 있으면 .wav 를 씁니다. (.wav 가 더 빨리 소리 남)
- 영상(MP4 등)은 자체 소리가 있으므로 효과음을 따로 넣으면 영상 소리와 겹칩니다.
- combo/ : 두 손가락 "대박!" 콤보용 움짤 (비어 있으면 칭찬 반응 중에서 골라 크게 보여줌)
- 시즌 : media 아래에 새 폴더(예: 학생작-2학기)를 만들고 같은 구조로 넣으면 리모컨 "시즌 변경"으로 바꿀 수 있습니다.
         새 시즌에 없는 반응 폴더는 default 의 움짤을 사용합니다.

_sounds/ 시스템 효과음 (.wav 또는 .mp3, 이름만 맞추면 됨)
  timer_end        타이머 종료
  roulette         룰렛 도는 소리 (약 2.8초)
  roulette_done    룰렛 결과
  confetti         색종이(길게 누르기)
  combo            대박 콤보
  point            모둠 점수 +1
기본으로 직접 합성한 .wav 6개가 들어 있습니다. 바꾸고 싶으면 같은 이름의 .wav 를 지우고
원하는 .mp3(예: point.mp3)를 넣으세요. 기본음을 다시 만들려면 pc-app 에서 python tools/gen_sounds.py

저작권: 직접 만든 이미지, 학생 작품(동의), 자유 이용(CC0 등) 자료를 권장합니다.

저장소(GitHub)에는 직접 만든 픽셀아트 움짤+효과음 3벌만 들어 있습니다: default/clap(박수), default/oops(아쉬워), default/combo(대박).
다른 반응 움짤·영상은 저작권 때문에 들어 있지 않습니다. 위 방법대로 default/<반응id>/ 폴더에 직접 넣으세요.
(지금 반응 id: great, clap, oops, funny, combo / 효과음 이름: timer_end, roulette, roulette_done, confetti, combo, point,
 attention, ox_o, ox_x, count_tick, count_go, noise_alarm, study_focus, study_break)
_bgm/ 활동 배경음악 (mp3·wav) — 기본곡은 tools/gen_sounds.py 로 직접 합성한 오르골
