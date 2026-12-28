@echo off
REM NBT Dash and NBT HUD Installer for Windows (pick the app in the window): needs Python 3 from python.org
cd /d "%~dp0"
where pyw >nul 2>nul && (start "" pyw nbtdash_app.py) || (start "" pythonw nbtdash_app.py)
