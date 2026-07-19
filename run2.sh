#!/bin/bash

cd docker
# Ensure local bind-mount directories exist with host user permissions
mkdir -p data1 data2

# slop
# Ensure we stop containers when the script exits (including Ctrl+C)
cleanup() {
    echo ""
    echo "Stopping containers..."
    docker compose -f docker-compose.2.yml down
}
trap cleanup EXIT

echo "Starting test instances..."
docker compose -f docker-compose.2.yml up -d --build

echo "Waiting for web interfaces to be ready..."
for port in 8080 8081; do
    until curl -s -I "http://localhost:$port" 2>&1 | grep -q "HTTP/1.1"; do
        sleep 0.5
    done
    echo "Client on port $port is ready!"
done

echo "Opening web interfaces in browser..."
xdg-open http://localhost:8080
xdg-open http://localhost:8081

echo "Containers are running in the background."
echo "Showing logs below. Press Ctrl+C to terminate both instances."
echo "------------------------------------------------------------"
docker compose -f docker-compose.2.yml logs -f
