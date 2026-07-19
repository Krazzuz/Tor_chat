@echo off
setlocal enabledelayedexpansion

pushd docker

:: Ensure local bind-mount directory exists
if not exist data mkdir data

echo Starting client instance...
docker compose -f docker-compose.yml up -d --build

echo Waiting for web interface to be ready...
:loop
curl -s -I http://localhost:8080 >nul 2>&1
if errorlevel 1 (
    timeout /t 1 /nobreak >nul
    goto loop
)
echo Client on port 8080 is ready!

echo Opening web interface in browser...
start http://localhost:8080

echo Containers are running in the background.
echo Showing logs below. Press Ctrl+C to terminate the instance.
echo ------------------------------------------------------------
docker compose -f docker-compose.yml logs -f

echo.
echo Stopping containers...
docker compose -f docker-compose.yml down

popd
