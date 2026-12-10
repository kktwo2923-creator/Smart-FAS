CC ?= cc
OUT ?= /tmp/sfas-frames-build
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic
.PHONY: all test
all: $(OUT)/sfas_frames.o
$(OUT):
	mkdir -p $@
$(OUT)/sfas_frames.o: sfas_frames.c sfas_frames.h | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/frames_test: tests/frames_test.c sfas_frames.c sfas_frames.h | $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) $< -o $@
test: all $(OUT)/frames_test
	$(OUT)/frames_test
