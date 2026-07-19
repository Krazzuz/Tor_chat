SRC = ../src/*.c
OUT = ../build/server

UNAME := $(shell uname -s 2>/dev/null || echo Windows)

ifeq ($(UNAME), Darwin)
    CC     = clang
    CFLAGS = $(shell pkg-config --cflags libwebsockets) \
             $(shell pkg-config --cflags openssl) \
             $(shell pkg-config --cflags libsodium) -pthread
    LIBS   = $(shell pkg-config --libs libwebsockets) \
             $(shell pkg-config --libs openssl) \
             $(shell pkg-config --libs libsodium) -pthread
endif

ifeq ($(UNAME), Linux)
    CC     = gcc
    CFLAGS = $(shell pkg-config --cflags libwebsockets) \
             $(shell pkg-config --cflags libsodium) -pthread
    LIBS   = $(shell pkg-config --libs libwebsockets) \
             $(shell pkg-config --libs libsodium) -pthread
endif

ifeq ($(UNAME), Windows)        
    CC     = gcc
    CFLAGS = $(shell pkg-config --cflags libwebsockets)
    LIBS   = $(shell pkg-config --libs libwebsockets) -lws2_32
    OUT    = server.exe
endif

$(OUT): $(SRC)
	$(CC) $(SRC) -o $(OUT) $(CFLAGS) $(LIBS)

test: ../tests/test_backend.c
	$(CC) ../tests/test_backend.c -o ../build/test_backend $(CFLAGS) $(LIBS)
	../build/test_backend