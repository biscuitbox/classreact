# ClassReact — 수업 리액션 리모컨

교사가 손에 든 **터치 리모컨**(Guition JC4827W543, ESP32-S3 4.3")을 누르면, 노트북 화면(PPT·브라우저 위)에
반응 움짤·자막·효과음과 수업 도구(룰렛·타이머·모둠 점수·주목!·O/X·공부 타이머 등)가 잠깐 떴다가 사라집니다.
리모컨은 블루투스 **키보드**로 연결되고, 노트북의 트레이 앱이 그 키를 받아 투명한 화면 위에 그려 줍니다.
PPT 슬라이드 넘기기·레이저·볼륨 같은 **발표 리모컨** 기능과, 와이파이로 시간·날씨를 받는 **탁상시계**도 들어 있습니다.

> 📘 **만드는 법·사용설명서 (초보자용)**: https://biscuitbox.github.io/science-toolbox/maker/classreact/  
> ⬇ **노트북 앱 exe · 리모컨 펌웨어**: [Releases](https://github.com/biscuitbox/classreact/releases/latest)

```
docs/      PRD (prd-beginner.md 초보자용, prd-expert.md 숙련자용)
firmware/  리모컨 펌웨어 (PlatformIO, Arduino-ESP32)
pc-app/    Windows 트레이·오버레이 앱 (Python + PySide6)
```

## 기능

**노트북 화면 (pc-app)**
- 반응 4개 — 최고! · 박수 · 아쉬워 · 웃음 (탭 = 보통, 길게 = 크게 + 색종이, 두 손가락 = "대박!")
  - 반응마다 폴더 하나: GIF/WebP/PNG/JPG 또는 소리 있는 MP4/WebM/MOV, 모두 나올 때까지 겹치지 않게 랜덤
- 수업 도구: 발표자 룰렛, 타이머(1·3·5·10분, ±1분, 일시정지), 조용히! 화면 가림, 모두 닫기,
  주목!(차임 + 큰 글자), O/X 3·2·1 카운트다운 · O 정답 · X 오답, 스포트라이트(마우스 주변만 밝게),
  복사한 주소를 QR 로 띄우기, 배경음악, 소음 신호등(노트북 마이크 · 수업/모둠/시험 모드)
- 공부 타이머(뽀모도로 25/5분): 오른쪽에 **도트 모래시계** — 모래가 다 떨어지면 뒤집히며 휴식
- 모둠 점수판(6모둠, ±1), 오늘 반응 통계, 움짤 시즌(세트) 바꾸기, 움짤 미리보기
- 창이 포커스를 가져가지 않아 PPT 조작이 그대로 됩니다 (클릭도 통과)

**리모컨 (firmware)** — 위쪽 탭 6개
| 탭 | 내용 |
|---|---|
| ★ | 자주 쓰는 버튼 12개까지 모아 두기 ('★ 편집' → 다른 탭에서 버튼을 눌러 추가/빼기) |
| 반응 | 반응 4개(크게) + 대박 · 오늘 통계 · 시즌 변경 · 자막 켬/끔 |
| 도구 | 룰렛 · 주목 · 조용히 · 모두 닫기 · O/X · 스포트라이트 · QR · 배경음악 · 소음 신호등 · 소음 모드 |
| 시간 | 타이머 버튼, 공부 타이머, 시계, 절전 + 오른쪽 **도트 모래시계**(누르면 크게, 블루투스 없이도 혼자 동작) |
| 발표 | PPT 이전/다음, 처음부터·현재부터·끝내기, 번호로 이동, 검은/흰 화면, 레이저·펜·지우개·화살표, 동영상, 커서 숨김, 소리 −/음소거/+ |
| 모둠 | 1~6모둠 (탭 +1, 길게 −1), 점수판 고정, 점수 초기화(2초 길게) |

- **탁상시계**: 아날로그 시계 + '오전 9:41' + 날씨·기온·습도·미세/초미세먼지(Open-Meteo). 와이파이는 리모컨에서
  주변 목록을 골라 화면 키보드로 비밀번호 입력(3개까지 저장), 30분마다 잠깐 켜서 시간·날씨를 받고 꺼짐.
  와이파이가 없으면 손으로 시계 맞추기. 화면 방향 4가지, 초침 켬/끔. 설정 '안 만지면 → 3분 뒤 시계로'.
- 화면 모양 **어둡게/밝게**, 화면 밝기, 자동 어둡게, 배터리 잔량·충전 표시, 절전(BOOT·터치로 깨어남),
  터치 방향 뒤집기, 블루투스 기억 지우기 — 설정은 오른쪽 위 '설정' 칸을 2초 누르거나 BOOT 버튼 3초

## 1. 노트북 앱 (Windows)
```
cd pc-app
python -m pip install -r requirements.txt
run.bat                     (또는 python run.py)
python tools/gen_sounds.py  (기본 효과음·배경음악이 없으면 만들기 — 저장소에 이미 들어 있음)
```
- 작업표시줄 오른쪽 노란 "!" 아이콘 → 우클릭 메뉴로 모든 기능 테스트.
- 리모컨 없이 테스트: `Ctrl+Alt+1~4` 반응, `0` 모두 닫기, `B` 대박, `R` 룰렛, `T` 타이머, `Y` 타이머 일시정지,
  `Q` 조용히, `S` 통계, `P` 점수판, `V` 움짤 미리보기, `C` 자막, `A` 주목, `K` O/X 카운트다운, `O`/`X` 정답/오답,
  `L` 스포트라이트, `U` QR, `J` 배경음악, `N` 소음 신호등, `W` 공부 타이머, `H` 공부 끝.
- 설정: `pc-app/config.yaml` (반응 이름·자막·타이머 시간·공부 시간·모둠 이름·소음 모드 등). 룰렛 명단: `pc-app/data/students.txt`.
- 배포용 exe: `build.bat` → `%USERPROFILE%\ClassReact_dist\ClassReact\ClassReact.exe` 와 `ClassReact.zip`
  (USB 로 학교 노트북에 복사해 압축 풀고 실행).

### 움짤
박수·아쉬워·대박에는 직접 만든 픽셀아트 움짤과 효과음이 하나씩 들어 있습니다(`pc-app/media/default/`의
`clap/clap_seal`, `oops/oops_seal`, `combo/combo_gourd`). 만드는 코드는
[과학 도구상자](https://github.com/biscuitbox/science-toolbox/tree/main/maker/classreact/gifs)에 있습니다.
그 밖의 반응 움짤·영상은 저작권 때문에 올리지 않았습니다. `pc-app/media/default/<반응id>/` (`great`, `clap`, `oops`,
`funny`, `combo`) 폴더를 만들고 직접 만든 이미지, 학생 작품(동의), 자유 이용(CC0) 자료를 넣으세요.
영상(MP4 등)을 넣었다면 `python tools/extract_audio.py` 를 한 번 실행하면 더 빨리 뜹니다. 자세한 내용은
`pc-app/media/README.txt`. 저장소의 `media/_sounds`(효과음), `media/_bgm`(배경음악)은 코드로 직접 합성한 소리입니다.

## 2. 리모컨 펌웨어
보드: Guition **JC4827W543C** (ESP32-S3 N4R8, 4.3" 480×272 NV3041A QSPI, GT911 터치, 배터리 커넥터).
1. VS Code + PlatformIO → `firmware` 폴더 열기 (사용자 폴더 이름이 한글이면 PlatformIO 를 `C:\pio` 같은 영문 경로에 설치).
2. 라벨 글자를 바꿨다면 `python tools/gen_labels.py` (Pillow, 윈도우 '맑은 고딕' 필요) — 한글은 미리 그린 그림 글자.
3. 보드를 USB-C 로 연결 → **Upload**. 업로드가 "Wrong boot mode" 로 실패하면 **BOOT 를 누른 채 RST** 를 눌렀다 떼고 다시.
   업로드가 끝나면 RST 한 번.
4. 윈도우 설정 → 블루투스 → 장치 추가 → **ClassReact**. (펌웨어를 바꾼 뒤 소리 버튼 등이 안 되면 장치를 제거하고 다시 연결)
5. 하드웨어 메모 (`include/config.h`): 이 보드는 `LCD_IPS false`(true 면 색이 반전됨), PSRAM 켬(`qio_opi`),
   배터리 전압 = GPIO5 × 2.

## 키 프로토콜 (리모컨 → 노트북)
| 키 | 동작 |
|---|---|
| F13~F16 | 반응 1~4 (config.yaml `reactions` 순서) |
| Shift+F13~F16 | 반응 크게 + 색종이 (길게 누르기) |
| Ctrl+F13~F24 | 대박, 룰렛, 1분, 3분, 타이머 끄기, 조용히, 모두 닫기, 점수판 고정, 점수 초기화, 통계, 시즌, 자막 |
| F17~F24 | 주목, O/X 카운트다운, O, X, 스포트라이트, QR, 배경음악, 소음 신호등 |
| Shift+F17~F24 | 소음 모드, 5분, 10분, +1분, −1분, 타이머 일시정지, 공부 타이머 시작/멈춤, 공부 끝 |
| Ctrl+Shift+F13~F18 / F19~F24 | 모둠 1~6 +1 / −1 |

발표 탭은 PageUp/PageDown·F5·B/W·Ctrl+L 같은 **일반 키**를 보내므로 노트북 앱이 아니라 PowerPoint 가 받습니다
(슬라이드 쇼 창을 한 번 클릭해 두기). `firmware/include/protocol.h` 와 `pc-app/classreact/protocol.py` 는 항상 같이 고치세요.

## 참고
- 리모컨의 주목·O/X·발표·타이머·소음 신호등 아이디어는 '교탁 도우미', 탁상시계·와이파이 화면과 색은
  '스터디패드'(biscuitbox science-toolbox)를 참고했습니다.
- 개발 기록과 설계: `docs/prd-beginner.md`, `docs/prd-expert.md`, 개발 도우미용 메모: `CLAUDE.md`.
