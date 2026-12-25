# make run     build it and start it
# make check   test whether your trackpad can see your cap
# make record  run it and save every contact, to see why a twist was missed
# make replay  show what the app made of that recording
# make test    run the simulated trackpad tests (works on Linux too)

FLAGS = -std=gnu11 -Wall -Wextra -O2
MAC = -fobjc-arc -mmacosx-version-min=12.0 -framework AppKit -framework ApplicationServices -framework CoreAudio
SOURCES = src/main.m src/dial.m src/platform_mac.m src/knob.c

build/twistoff: $(SOURCES) src/dial.h src/knob.h src/platform.h
	@mkdir -p build
	clang $(FLAGS) $(MAC) -o $@ $(SOURCES)

.PHONY: run check record replay test clean
run: build/twistoff
	./build/twistoff

check: build/twistoff
	@./build/twistoff --check || true

record: build/twistoff
	@./build/twistoff --record || true

LOG = twistoff-log.csv
replay:
	@mkdir -p build
	@$(CC) $(FLAGS) -o build/replay src/knob.c tests/replay.c -lm
	@./build/replay $(LOG)

test:
	@mkdir -p build
	$(CC) $(FLAGS) -o build/test src/knob.c tests/test_knob.c -lm
	./build/test

clean:
	rm -rf build
