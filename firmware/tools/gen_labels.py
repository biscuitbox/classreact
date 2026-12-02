"""리모컨 화면의 한글 라벨을 1비트 비트맵으로 미리 그려 include/labels.h 를 만듭니다.

ESP32 화면 라이브러리에는 한글 글꼴이 기본으로 없어서, 윈도우의 맑은 고딕으로
글자를 그림으로 만들어 넣습니다.

사용법 (firmware 폴더에서):
    python tools/gen_labels.py
라벨 글자를 바꾸려면 아래 LABELS 의 텍스트만 고치고 다시 실행하세요.
(ID 이름이나 순서를 바꾸면 src/main.cpp 도 같이 고쳐야 합니다.)
"""
from __future__ import annotations

import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONT_BOLD = r"C:\Windows\Fonts\malgunbd.ttf"
FONT_REG = r"C:\Windows\Fonts\malgun.ttf"

# (ID, 텍스트, 글자 크기 px, 굵게?)   텍스트 안의 \n 은 두 줄 (가운데 정렬)
LABELS: list[tuple[str, str, int, bool]] = [
    # 반응 1~4 (PC config.yaml reactions 순서와 동일)
    ("R1", "최고!", 26, True),
    ("R2", "박수", 26, True),
    ("R3", "아쉬워", 26, True),
    ("R4", "웃음", 26, True),
    # 탭
    ("TAB_FAV", "★", 20, True),
    ("TAB_REACT", "반응", 18, True),
    ("TAB_TOOLS", "도구", 18, True),
    ("TAB_TIME", "시간", 18, True),
    ("TAB_PRES", "발표", 18, True),
    ("TAB_TEAMS", "모둠", 18, True),
    # 반응 탭 아래 줄
    ("T_COMBO", "대박!", 22, True),
    ("T_STATS", "오늘 통계", 18, True),
    ("T_SEASON", "시즌 변경", 18, True),
    ("T_CAPTION", "자막 켬/끔", 18, True),
    # 도구 탭
    ("T_ROULETTE", "발표자 룰렛", 18, True),
    ("T_ATTN", "주목!", 22, True),
    ("T_QUIET", "조용히!", 20, True),
    ("T_DISMISS", "모두 닫기", 18, True),
    ("T_OX_COUNT", "O/X 3·2·1", 18, True),
    ("T_OX_O", "O 정답", 20, True),
    ("T_OX_X", "X 오답", 20, True),
    ("T_SPOT", "스포트라이트", 17, True),
    ("T_QR", "QR 띄우기", 18, True),
    ("T_BGM", "배경음악", 18, True),
    ("T_NOISE", "소음 신호등", 18, True),
    ("T_NOISE_MODE", "소음 모드", 18, True),
    # 시간 탭
    ("TM_1", "1분", 22, True),
    ("TM_3", "3분", 22, True),
    ("TM_5", "5분", 22, True),
    ("TM_10", "10분", 22, True),
    ("TM_PLUS", "+1분", 20, True),
    ("TM_MINUS", "-1분", 20, True),
    ("TM_PAUSE", "일시정지", 18, True),
    ("TM_OFF", "타이머 끄기", 17, True),
    ("ST_STUDY", "공부 타이머\n시작·멈춤", 16, True),
    ("ST_STOP", "공부 끝", 18, True),
    ("L_TIMER", "타이머", 15, True),
    ("L_FOCUS", "집중", 15, True),
    ("L_BREAK", "휴식", 15, True),
    ("L_PAUSED", "멈춤", 15, True),
    ("L_DONE", "끝!", 15, True),
    ("L_NO_TIMER", "타이머 없음", 15, False),
    # 발표 탭 (PowerPoint 슬라이드 쇼 단축키)
    ("P_PREV", "◀ 이전", 22, True),
    ("P_NEXT", "다음 ▶", 22, True),
    ("P_START", "처음\n부터", 14, True),
    ("P_HERE", "현재\n부터", 14, True),
    ("P_END", "끝내기", 15, True),
    ("P_GOTO", "번호\n이동", 14, True),
    ("P_BLACK", "검은\n화면", 14, True),
    ("P_WHITE", "흰\n화면", 14, True),
    ("P_LASER", "레이저", 15, True),
    ("P_PEN", "펜", 16, True),
    ("P_ERASER", "지우개", 15, True),
    ("P_CLEAR", "다\n지우기", 14, True),
    ("P_ARROW", "화살표", 15, True),
    ("P_CURSOR", "커서\n숨김", 14, True),
    ("P_VIDEO", "동영상", 15, True),
    ("P_VOLDN", "소리 -", 15, True),
    ("P_MUTE", "음소거", 15, True),
    ("P_VOLUP", "소리 +", 15, True),
    # 번호 이동 화면
    ("NP_TITLE", "슬라이드 번호", 18, True),
    ("NP_DEL", "지움", 20, True),
    ("NP_GO", "이동", 22, True),
    ("NP_CANCEL", "취소", 18, True),
    # 모둠
    ("G1", "1모둠", 22, True),
    ("G2", "2모둠", 22, True),
    ("G3", "3모둠", 22, True),
    ("G4", "4모둠", 22, True),
    ("G5", "5모둠", 22, True),
    ("G6", "6모둠", 22, True),
    ("T_SCOREBOARD", "점수판 고정", 17, True),
    ("T_RESET", "점수 초기화", 17, True),
    ("PLUS1", "+1", 18, True),
    ("MINUS1", "-1", 18, True),
    # 즐겨찾기
    ("STAR", "★", 14, True),
    ("FAV_EDIT", "★ 편집", 15, True),
    ("FAV_DONE", "완료", 16, True),
    ("H_FAV_EMPTY", "자주 쓰는 버튼을 여기 모아 두세요", 18, True),
    ("H_FAV_HOW", "오른쪽 아래 '★ 편집' → 탭을 돌며 버튼을 누르면 ★ 추가", 13, False),
    ("H_FAV_EDITING", "★ 편집 중: 누르면 추가/빼기", 13, True),
    ("FAV_ADDED", "★ 추가", 15, True),
    ("FAV_REMOVED", "★ 뺌", 15, True),
    ("FAV_FULL", "★는 12개까지", 15, True),
    # 안내 문구
    ("H_REACT", "길게 = 크게+색종이 · 두 손가락 = 대박", 13, False),
    ("H_TEAM", "탭 +1 · 길게 -1", 13, False),
    ("H_PRES", "슬라이드 쇼 화면을 먼저 한 번 클릭", 13, False),
    ("H_RESET_HOLD", "2초 길게 누르세요", 15, True),
    ("H_LONG_SMALL", "(길게)", 12, False),
    # 상태
    ("S_NOT_CONNECTED", "연결 안 됨!", 15, True),
    ("S_TOUCH_FLIP", "터치 방향 뒤집음", 15, True),
    ("S_CONNECTED", "블루투스 연결됨", 15, True),
    ("S_WAITING", "블루투스 연결 대기", 15, True),
    # 설정 화면 (BOOT 버튼 3초 / 오른쪽 위 2초)
    ("SET_TITLE", "설정", 20, True),
    ("SET_CORNER", "설정", 13, False),
    ("H_SETTINGS_HOLD", "계속 누르면 설정", 15, True),
    ("SET_FLIP", "터치 방향 뒤집기", 22, True),
    ("SET_EXIT", "나가기", 20, True),
    ("SET_NOW_NORMAL", "현재: 기본 방향", 14, False),
    ("SET_NOW_FLIPPED", "현재: 뒤집은 방향", 14, False),
    ("H_SETTINGS", "누른 곳에 점이 찍히면 정상 · BOOT 버튼도 나가기", 13, False),
    ("SET_BRIGHT", "화면 밝기", 17, True),
    ("SET_DIM", "안 만지면", 17, True),
    ("SET_BT", "BT 지우기", 17, True),
    ("SET_THEME", "화면 모양", 17, True),
    ("WX_SOON", "곧 날씨를 받아 와요", 15, False),
    ("WX_FAIL", "날씨를 못 받았어요", 15, False),
    ("WX_KEEP", "시계는 그대로 가요", 13, False),
    ("SET_BT_AGAIN", "한 번 더 누르면 지움", 15, True),
    ("SET_BAT", "배터리 점검", 16, True),
    ("SET_WIFI", "Wi-Fi 설정", 16, True),
    ("SET_CITY", "날씨 지역", 16, True),
    ("V_B1", "어둡게", 14, False),
    ("V_B2", "보통", 14, False),
    ("V_B3", "밝게", 14, False),
    # '안 만지면' 값 (config.h DIM_OPTIONS_MS 순서)
    ("V_D1", "1분 뒤 어둡게", 14, False),
    ("V_D3", "3분 뒤 어둡게", 14, False),
    ("V_D10", "10분 뒤 어둡게", 14, False),
    ("V_DCLOCK", "3분 뒤 시계로", 14, False),
    ("V_DOFF", "안 함", 14, False),
    # '화면 모양' 값 중 색 반전 (패널 INVON/INVOFF 를 바꿈)
    ("V_TH_DI", "어둡게·색 반전", 14, False),
    ("V_TH_LI", "밝게·색 반전", 14, False),
    # 시간 탭 / 공부 타이머 모래시계
    ("TM_CLOCK", "시계", 20, True),
    ("STUDY_TITLE", "공부 타이머", 20, True),
    ("L_SET", "세트", 15, True),
    ("H_TAP_BIG", "누르면 크게", 12, False),
    ("H_TAP_BACK", "아무 곳이나 누르면 돌아가기", 13, False),
    ("L_STUDY_OFF", "공부 타이머\n꺼짐", 13, False),
    # 탁상시계
    ("AM", "오전", 22, True),
    ("PM", "오후", 22, True),
    ("WD0", "일요일", 20, True),
    ("WD1", "월요일", 20, True),
    ("WD2", "화요일", 20, True),
    ("WD3", "수요일", 20, True),
    ("WD4", "목요일", 20, True),
    ("WD5", "금요일", 20, True),
    ("WD6", "토요일", 20, True),
    ("WX0", "맑음", 20, True),
    ("WX1", "구름 조금", 20, True),
    ("WX2", "흐림", 20, True),
    ("WX3", "안개", 20, True),
    ("WX4", "비", 20, True),
    ("WX5", "소나기", 20, True),
    ("WX6", "눈", 20, True),
    ("WX7", "뇌우", 20, True),
    ("GR0", "좋음", 16, True),
    ("GR1", "보통", 16, True),
    ("GR2", "나쁨", 16, True),
    ("GR3", "매우나쁨", 16, True),
    ("L_PM10", "미세", 15, False),
    ("L_PM25", "초미세", 15, False),
    ("L_HUMID", "습도", 15, False),
    ("CLK_NEED_WIFI", "시계를 맞춰 주세요\n화면을 길게 누르세요", 18, True),
    ("CLK_WAIT", "인터넷 시간 받는 중…", 17, True),
    ("CLK_OLD", "오래된 날씨", 13, False),
    # 날씨 지역 (config.h CITIES 순서)
    ("CITY_TITLE", "날씨 지역", 18, True),
    ("CITY0", "서울", 18, True),
    ("CITY1", "인천", 18, True),
    ("CITY2", "수원", 18, True),
    ("CITY3", "춘천", 18, True),
    ("CITY4", "강릉", 18, True),
    ("CITY5", "청주", 18, True),
    ("CITY6", "대전", 18, True),
    ("CITY7", "천안", 18, True),
    ("CITY8", "전주", 18, True),
    ("CITY9", "광주", 18, True),
    ("CITY10", "목포", 18, True),
    ("CITY11", "대구", 18, True),
    ("CITY12", "포항", 18, True),
    ("CITY13", "울산", 18, True),
    ("CITY14", "부산", 18, True),
    ("CITY15", "창원", 18, True),
    ("CITY16", "제주", 18, True),
    # Wi-Fi 설정 화면
    ("WIFI_TITLE", "Wi-Fi 고르기 (시계·날씨용)", 17, True),
    ("WIFI_SCAN", "다시 찾기", 16, True),
    ("WIFI_FORGET", "저장 지우기", 16, True),
    ("WIFI_SYNC", "지금 받기", 16, True),
    ("WIFI_CLOCKSET", "시계 맞추기", 16, True),
    ("WIFI_SCANNING", "주변 Wi-Fi 를 찾는 중…", 16, True),
    ("WIFI_NOT_FOUND", "Wi-Fi 를 못 찾았어요 (2.4GHz 만 보여요)", 15, True),
    ("WIFI_TIP", "누르면 비밀번호 입력 · 로그인 화면 있는 Wi-Fi 는 안 됨", 13, False),
    ("WS_NONE", "저장된 Wi-Fi 없음", 14, True),
    ("WS_SAVED", "저장됨:", 14, True),
    ("WS_OK", "시간·날씨 받음", 14, True),
    ("WS_FAIL", "연결 실패", 14, True),
    ("WS_CONN", "연결 중…", 14, True),
    ("WS_TRY", "연결해 보는 중…", 15, True),
    ("WS_SAVED_OK", "연결됨 — 저장했어요", 15, True),
    ("WS_FAIL_PW", "연결 실패 — 비밀번호를 확인하세요", 15, True),
    # 화면 키보드
    ("KB_CONNECT", "연결", 18, True),
    ("KB_CANCEL", "취소", 16, True),
    ("KB_SPACE", "띄어쓰기", 14, True),
    # 시계 맞추기 / 화면 방향
    ("CS_TITLE", "시계 맞추기", 18, True),
    ("CS_Y", "년", 16, True),
    ("CS_MO", "월", 16, True),
    ("CS_D", "일", 16, True),
    ("CS_H", "시", 16, True),
    ("CS_MI", "분", 16, True),
    ("CS_SAVE", "저장", 18, True),
    ("CS_ORIENT", "화면 방향", 15, True),
    ("OR0", "기본", 14, False),
    ("OR1", "오른쪽 90°", 14, False),
    ("OR2", "뒤집기 180°", 14, False),
    ("OR3", "왼쪽 90°", 14, False),
    ("H_CLOCK_LONG", "길게 누르면 시계 맞추기·방향", 13, False),
    ("H_STUDY_CTRL", "누르면 시작/멈춤 · 길게 누르면 나가기", 13, False),
    # v0.9 탁상시계 (스터디패드 탁상시계 참고: 아날로그 시계 + 큰 시각 + 날씨 카드)
    ("CN1", "1", 24, True), ("CN2", "2", 24, True), ("CN3", "3", 24, True), ("CN4", "4", 24, True),
    ("CN5", "5", 24, True), ("CN6", "6", 24, True), ("CN7", "7", 24, True), ("CN8", "8", 24, True),
    ("CN9", "9", 24, True), ("CN10", "10", 24, True), ("CN11", "11", 24, True), ("CN12", "12", 24, True),
    ("BD0", "0", 50, True), ("BD1", "1", 50, True), ("BD2", "2", 50, True), ("BD3", "3", 50, True),
    ("BD4", "4", 50, True), ("BD5", "5", 50, True), ("BD6", "6", 50, True), ("BD7", "7", 50, True),
    ("BD8", "8", 50, True), ("BD9", "9", 50, True), ("BDC", ":", 50, True),
    ("MD0", "0", 30, True), ("MD1", "1", 30, True), ("MD2", "2", 30, True), ("MD3", "3", 30, True),
    ("MD4", "4", 30, True), ("MD5", "5", 30, True), ("MD6", "6", 30, True), ("MD7", "7", 30, True),
    ("MD8", "8", 30, True), ("MD9", "9", 30, True), ("MDM", "-", 30, True), ("MDDEG", "°", 30, True),
    ("AM2", "오전", 24, False),
    ("PM2", "오후", 24, False),
    ("L_MONTH", "월", 17, False),
    ("L_DAY", "일", 17, False),
    ("WS0", "일", 17, False), ("WS1", "월", 17, False), ("WS2", "화", 17, False), ("WS3", "수", 17, False),
    ("WS4", "목", 17, False), ("WS5", "금", 17, False), ("WS6", "토", 17, False),
    ("L_DOT", "·", 17, False),
    ("TIME_CHECK", "시간 확인 필요", 24, True),
    ("TIME_CHECK2", "화면을 눌러 시간 맞추기", 14, False),
    ("MENU_TITLE", "시계 메뉴", 20, False),
    ("M_SET", "시간 맞추기", 20, False),
    ("M_WIFI", "와이파이·날씨", 18, False),
    ("M_LIGHT", "모양: 밝게", 18, False),
    ("M_DARK", "모양: 어둡게", 18, False),
    ("M_SEC_ON", "초침: 켬", 18, False),
    ("M_SEC_OFF", "초침: 끔", 18, False),
    ("M_DIR", "방향 바꾸기", 18, False),
    ("M_CLOSE", "닫기", 20, False),
    ("M_EXIT", "시계 나가기", 16, False),
    ("DIR_HELP", "아래로 둘 쪽 가장자리를 누르세요", 18, True),
    ("DIR_CANCEL", "가운데를 누르면 취소", 14, False),
    ("CS_NET", "인터넷 시간", 16, False),
    # v0.9 와이파이·날씨 (스터디패드 방식)
    ("W_TITLE", "와이파이·날씨", 18, True),
    ("W_SCAN_TITLE", "와이파이 고르기", 18, True),
    ("W_ADD", "+ 주변 와이파이 찾아서 추가", 16, True),
    ("W_MANUAL", "직접 입력", 16, False),
    ("W_RESCAN", "다시 찾기", 16, False),
    ("W_LOC", "날씨 위치", 15, False),
    ("W_DEL", "지우기", 14, False),
    ("W_SURE", "정말?", 14, True),
    ("W_SAVED_TAG", "저장됨", 14, False),
    ("W_EMPTY", "저장된 와이파이가 없어요 (3개까지)", 15, False),
    ("W_HELP1", "목록에 없는 숨긴 와이파이는 [직접 입력]", 13, False),
    ("W_HELP2", "5GHz 전용 와이파이는 쓸 수 없어요", 13, False),
    ("W_ERR_PW", "비밀번호 확인", 15, True),
    ("W_ERR_NOAP", "와이파이를 못 찾았어요", 15, True),
    ("W_ERR_NET", "인터넷 응답 없음", 15, True),
    ("W_OK", "연결 잘 됨", 15, True),
    ("W_TRYING", "연결해 보는 중…", 15, True),
    ("W_SYNC", "지금 받기", 15, False),
    ("KB_TITLE_PW", "비밀번호", 18, True),
    ("KB_TITLE_SSID", "와이파이 이름", 18, True),
    ("KB_OF", "의 비밀번호", 14, False),
    ("KB_UPPER", "대문자", 14, False),
    ("KB_DEL", "지움", 15, False),
    ("KB_OK", "확인", 20, True),
    # v0.10 공부 타이머 메뉴 (모래시계를 누르면 위에 뜸)
    ("SP_TITLE", "공부 타이머", 18, False),
    ("SP_START", "시작", 20, False),
    ("SP_PAUSE", "멈춤", 20, False),
    ("SP_RESUME", "계속", 20, False),
    ("SP_RESTART", "처음부터", 18, False),
    ("SP_P25", "25분 / 5분", 17, False),
    ("SP_P50", "50분 / 10분", 17, False),
    ("SP_P15", "15분 / 3분", 17, False),
    ("SP_ADD5", "+5분", 20, False),
    ("SP_EXIT", "나가기", 16, False),
    ("L_FOCUS_MIN", "집중", 13, False),
    ("L_BREAK_MIN", "휴식", 13, False),
    ("L_MIN", "분", 13, False),
    # 절전
    ("T_SLEEP", "절전", 20, True),
    ("SLEEP_MSG", "절전 모드 — BOOT 버튼을 누르면 켜져요", 16, True),
    ("BAT_TITLE", "배터리 핀 찾기 (전압 mV)", 17, True),
    ("BAT_HELP", "배터리를 뺐다 꽂을 때 1500~2100 사이로 바뀌는 핀 번호를 알려 주세요", 13, False),
    ("BAT_EXIT", "아무 곳이나 누르면 나가기", 13, False),
]


def render(text: str, size: int, bold: bool) -> tuple[int, int, bytes]:
    font = ImageFont.truetype(FONT_BOLD if bold else FONT_REG, size)
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    left, top, right, bottom = probe.multiline_textbbox((0, 0), text, font=font, spacing=1, align="center")
    left, top = int(left), int(top)
    w, h = int(right - left) + 2, int(bottom - top) + 2
    img = Image.new("L", (w, h), 0)
    ImageDraw.Draw(img).multiline_text((-left + 1, -top + 1), text, font=font, fill=255, spacing=1, align="center")
    stride = (w + 7) // 8
    out = bytearray(stride * h)
    px = img.load()
    for y in range(h):
        for x in range(w):
            if px[x, y] >= 110:
                out[y * stride + x // 8] |= 0x80 >> (x % 8)
    return w, h, bytes(out)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    dst = root / "include" / "labels.h"
    lines = [
        "// 자동 생성 파일 — tools/gen_labels.py 로 다시 만드세요. 직접 수정하지 마세요.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "struct Label { uint16_t w, h; const uint8_t *data; };",
        "",
        "enum LabelId : uint16_t {",
    ]
    lines += [f"  L_{lid}," for lid, *_ in LABELS]
    lines += ["  L_COUNT", "};", ""]
    total = 0
    for lid, text, size, bold in LABELS:
        w, h, data = render(text, size, bold)
        total += len(data)
        hexs = ",".join(f"0x{b:02X}" for b in data)
        lines.append(f"// {text}".replace("\n", " / "))
        lines.append(f"static const uint8_t LBL_{lid}[] = {{{hexs}}};")
    lines.append("")
    lines.append("static const Label LABELS[L_COUNT] = {")
    for lid, text, size, bold in LABELS:
        w, h, _ = render(text, size, bold)
        lines.append(f"  {{{w}, {h}, LBL_{lid}}},")
    lines.append("};")
    dst.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{dst} 생성: 라벨 {len(LABELS)}개, {total} bytes")
    for lid, text, size, bold in LABELS:  # 너비 확인용 (타일 폭: 4열 ~113px, 발표 작은 칸 ~62px)
        w, h, _ = render(text, size, bold)
        print(f"  {lid:16s} {w:3d}x{h:<3d} {text}".replace("\n", "/"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
