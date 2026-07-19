FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y \
    tor gcc make pkg-config \
    libwebsockets-dev libssl-dev libsodium-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY docker/ /app/docker/
COPY src/ /app/src/
COPY web/ /app/web/
COPY tests/ /app/tests/

# Ensure the build directory exists
RUN mkdir -p /app/build

# Convert CRLF line endings to LF to support running from Windows hosts
RUN sed -i 's/\r$//' docker/start.sh docker/torrc docker/Makefile

# Build the project from the docker directory (matching host)
WORKDIR /app/docker
RUN make

# Set working directory back to /app for execution
WORKDIR /app
CMD ["sh", "docker/start.sh"]

