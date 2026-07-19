#!/bin/bash

# slop
cd docker

# Ensure local bind-mount directory exists with host user permissions
mkdir -p data

# Ensure we stop containers when the script exits (including Ctrl+C)
cleanup() {
    echo ""
    echo "Stopping containers..."
    docker compose -f docker-compose.yml down
}
trap cleanup EXIT

echo "Starting client instance..."
docker compose -f docker-compose.yml up -d --build

echo "Waiting for web interface to be ready..."
for port in 8080; do
    until curl -s -I "http://localhost:$port" 2>&1 | grep -q "HTTP/1.1"; do
        sleep 0.5
    done
    echo "Client on port $port is ready!"
done

echo "Opening web interface in browser..."
xdg-open http://localhost:8080

echo "Containers are running in the background."
echo "Showing logs below. Press Ctrl+C to terminate the instance."
echo "------------------------------------------------------------"
docker compose -f docker-compose.yml logs -f
