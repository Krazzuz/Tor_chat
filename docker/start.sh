#!/bin/sh
mkdir -p /data
mkdir -p /app/tor_data/hidden_service
chmod 700 /app/tor_data/hidden_service

exec /app/build/server
