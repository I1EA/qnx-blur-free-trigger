# blurtrigger
#
# Default:
#   QNX_HOST set  -> qcc -Vgcc_ntox86_64   (QNX SDP 8.0, x86_64)
#   QNX_HOST unset -> gcc posix port (Linux)
#
# The posix port is the same C sources. QNX calls sit behind __QNX__.

SRCS := src/main.c src/port.c src/flight_sim.c src/predictor.c \
        src/capture.c src/trigger_rt.c src/trigger_naive.c src/load_gen.c

CC_POSIX ?= gcc
CFLAGS_POSIX ?= -std=c11 -D_GNU_SOURCE -Wall -Wextra -O2
LIBS_POSIX ?= -pthread -lrt -lm

QCC ?= qcc
QCC_SPEC := -Vgcc_ntox86_64
CFLAGS_QNX ?= -std=c11 -D_QNX_SOURCE -Wall -Wextra -O2
LIBS_QNX ?= -lm

.PHONY: all posix qnx clean

ifneq ($(QNX_HOST),)
.DEFAULT_GOAL := qnx
else
.DEFAULT_GOAL := posix
endif

all: $(.DEFAULT_GOAL)

posix: blurtrigger

blurtrigger: $(SRCS)
	$(CC_POSIX) $(CFLAGS_POSIX) -o $@ $(SRCS) $(LIBS_POSIX)

qnx:
ifndef QNX_HOST
	$(error QNX_HOST is not set. Source qnxsdp-env.sh from SDP 8.0, or run 'make posix')
endif
	@command -v $(QCC) >/dev/null 2>&1 || { echo "qcc not on PATH after sourcing qnxsdp-env.sh"; exit 1; }
	$(QCC) $(QCC_SPEC) $(CFLAGS_QNX) -o blurtrigger $(SRCS) $(LIBS_QNX)

clean:
	rm -f blurtrigger
