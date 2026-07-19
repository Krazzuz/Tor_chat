ifeq ($(OS),Windows_NT)
    ifneq (,$(findstring sh,$(SHELL)))
        RUN_CMD = ./run.sh
        RUN2_CMD = ./run2.sh
        CLEAN_CMD = rm -fr build/*
        MURDER_CMD = docker compose -f docker/docker-compose.yml down && docker compose -f docker/docker-compose.2.yml down && docker compose -f docker/docker-compose.test.yml down
        KONTAKT_ABBRUCH_CMD = sudo rm -fr docker/data/
        TEST_CMD = docker compose -f docker/docker-compose.test.yml build client1 && docker compose -f docker/docker-compose.test.yml run --rm client1 make -C /app/docker test
        SETUP_TEST_ENV_CMD = python -m venv venv && ./venv/Scripts/pip install -r tests/requirements.txt && echo "ready to test" && echo "Run 'source venv/Scripts/activate' to switch to it."
    else
        RUN_CMD = run.bat
        RUN2_CMD = run2.bat
        CLEAN_CMD = if exist build (rmdir /s /q build) & mkdir build
        MURDER_CMD = docker compose -f docker/docker-compose.yml down & docker compose -f docker/docker-compose.2.yml down & docker compose -f docker/docker-compose.test.yml down
        KONTAKT_ABBRUCH_CMD = echo "NOP!!!"
        TEST_CMD = docker compose -f docker/docker-compose.test.yml build client1 & docker compose -f docker/docker-compose.test.yml run --rm client1 make -C /app/docker test
        SETUP_TEST_ENV_CMD = python -m venv venv & venv\Scripts\pip install -r tests\requirements.txt & echo ready to test & echo Run 'venv\Scripts\activate.bat' to switch to it.
    endif
else
    RUN_CMD = ./run.sh
    RUN2_CMD = ./run2.sh
    CLEAN_CMD = rm -fr build/*
    MURDER_CMD = sudo pkill docker
    KONTAKT_ABBRUCH_CMD = sudo rm -fr docker/data/
    TEST_CMD = sudo docker compose -f docker/docker-compose.test.yml build client1 && sudo docker compose -f docker/docker-compose.test.yml run --rm client1 make -C /app/docker test
    SETUP_TEST_ENV_CMD = python3 -m venv venv && ./venv/bin/pip install -r tests/requirements.txt && echo "ready to test" && echo "Run 'source venv/bin/activate' to switch to it."
endif

.PHONY: all clean 2 murder kontakt_abbruch test setup_test_env test-unit test-js

all:
	$(RUN_CMD)

clean:
	$(CLEAN_CMD)

2:
	$(RUN2_CMD)

murder:
	$(MURDER_CMD)

kontakt_abbruch:
	$(KONTAKT_ABBRUCH_CMD)

test-unit:
	$(TEST_CMD)

test-js:
	node --test tests/app.test.js

test:
	./venv/bin/python3 tests/run_tests.py

