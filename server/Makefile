CC       = gcc
INCLUDES = -I../protocol -Iinclude
CFLAGS   = -Wall -Wextra -Werror -std=c99 -D_DEFAULT_SOURCE -D_GNU_SOURCE -O2 $(INCLUDES)
LDLIBS   = -lsqlite3 -lcrypto

TARGET   = server
SRCS     = $(wildcard src/*.c)
OBJS     = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	@if [ -z "$(SRCS)" ]; then \
		echo "No C source files in server/src/ yet."; \
		exit 0; \
	fi
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

asan: CFLAGS = -Wall -Wextra -Werror -std=c99 -D_DEFAULT_SOURCE -D_GNU_SOURCE -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer $(INCLUDES)
asan: clean $(TARGET)

check-proto:
	$(CC) -Wall -Wextra -Werror -std=c99 -I../protocol -fsyntax-only -x c - <<< '#include "protocol.h"'
	@echo "protocol.h check OK"

clean:
	rm -f $(OBJS) $(TARGET) server_asan
	rm -rf data/*.db data/*.db-*

.PHONY: all asan check-proto clean
