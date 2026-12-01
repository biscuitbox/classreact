@echo off
rem 개발용 실행 (처음 한 번: python -m pip install -r requirements.txt)
cd /d %~dp0
start "" pythonw run.py
