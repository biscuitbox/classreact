@echo off
rem ClassReact 를 설치 없이 실행되는 exe 로 만듭니다.
rem  - 빌드 중간 파일은 %TEMP%\classreact_build (Google Drive 동기화 폴더를 더럽히지 않음)
rem  - 결과물은 %USERPROFILE%\ClassReact_dist\ClassReact\  +  ClassReact.zip
rem  - 학생 기록(data\scores.json, stats.csv, students.txt)과 로그는 넣지 않습니다.
rem  사용: build.bat          (끝나면 멈춤)
rem        build.bat nopause  (자동화용)
chcp 65001 > nul
setlocal
cd /d %~dp0
set "WORK=%TEMP%\classreact_build"
set "OUT=%USERPROFILE%\ClassReact_dist"
set "APP=%OUT%\ClassReact"

python -m pip install -q -r requirements.txt pyinstaller || goto :err
python -m PyInstaller --noconfirm --clean --windowed --name ClassReact --distpath "%OUT%" --workpath "%WORK%" run.py || goto :err
rem 스펙 파일은 소스와 같은 드라이브에 있어야 해서(G: vs C: relpath 오류) 여기 만들고 지움
if exist ClassReact.spec del /q ClassReact.spec

copy /y config.yaml "%APP%\" > nul || goto :err
if exist "%APP%\media" rmdir /s /q "%APP%\media"
xcopy /e /i /q /y media "%APP%\media" > nul || goto :err
if not exist "%APP%\data" mkdir "%APP%\data"
copy /y data\students.example.txt "%APP%\data\" > nul

if exist "%OUT%\ClassReact.zip" del /q "%OUT%\ClassReact.zip"
powershell -NoProfile -Command "Compress-Archive -Path '%APP%' -DestinationPath '%OUT%\ClassReact.zip'" || goto :err

echo.
echo 완료: %APP%\ClassReact.exe
echo       %OUT%\ClassReact.zip  (USB 로 옮겨 학교 노트북에서 압축을 풀고 실행)
if /i not "%~1"=="nopause" pause
exit /b 0
:err
echo 빌드 실패
if /i not "%~1"=="nopause" pause
exit /b 1
