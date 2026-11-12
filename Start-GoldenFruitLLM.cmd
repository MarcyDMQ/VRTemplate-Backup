@echo off
setlocal
set "LLM_ROOT=%~dp0Saved\LocalLLM"
set "LLM_MODEL=%LLM_ROOT%\models\gemma-3-4b-it-Q4_K_M.gguf"
if not exist "%LLM_ROOT%\server\llama-server.exe" goto :missing
if not exist "%LLM_MODEL%" goto :missing
"%LLM_ROOT%\server\llama-server.exe" -m "%LLM_MODEL%" --alias golden-fruit --host 127.0.0.1 --port 8080 -c 4096 -t 8 -np 1 -ngl 0
if errorlevel 1 pause
exit /b
:missing
echo Golden Fruit model files were not found under Saved\LocalLLM.
pause
exit /b 1
