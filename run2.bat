@echo off
setlocal enabledelayedexpansion

pushd docker

:: Ensure local bind-mount directories exist
if not exist data1 mkdir data1
if not exist data2 mkdir data2

echo Starting test instances...
docker compose -f docker-compose.2.yml up -d --build

echo Waiting for web interfaces to be ready...
:loop8080
curl -s -I http://localhost:8080 >nul 2>&1
if errorlevel 1 (
    timeout /t 1 /nobreak >nul
    goto loop8080
)
echo Client on port 8080 is ready!

:loop8081
curl -s -I http://localhost:8081 >nul 2>&1
if errorlevel 1 (
    timeout /t 1 /nobreak >nul
    goto loop8081
)
echo Client on port 8081 is ready!

echo Opening web interfaces in browser...
start http://localhost:8080
start http://localhost:8081

echo Containers are running in the background.
echo Showing logs below. Press Ctrl+C to terminate both instances.
echo ------------------------------------------------------------
docker compose -f docker-compose.2.yml logs -f

echo.
echo Stopping containers...
docker compose -f docker-compose.2.yml down

popd
