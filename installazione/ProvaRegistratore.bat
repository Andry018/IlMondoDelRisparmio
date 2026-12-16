@echo off
rem Prova del registratore Custom: apre la finestra di mdr-prova-rt.
rem Funziona sia dalla cartella estratta dallo zip (programmi in "app") sia da quella installata.
rem Ogni scambio col registratore finisce in Documenti\prova-rt (da mandare a chi segue il programma).
rem Da riga di comando: mdr-prova-rt.exe <indirizzo> [--non-fiscale] [--cassetto] [--addestramento] ...
setlocal
cd /d "%~dp0"
set "EXE=mdr-prova-rt.exe"
if exist "app\mdr-prova-rt.exe" set "EXE=app\mdr-prova-rt.exe"
if not exist "%EXE%" (
    echo ERRORE: mdr-prova-rt.exe non trovato accanto a questo file.
    pause
    goto :eof
)
start "" "%EXE%"
