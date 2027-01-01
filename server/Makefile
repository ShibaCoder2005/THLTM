# Lệnh build (chạy trong thư mục server/)
#
# ┌─────────────────┬─────────────────────────────────────────────────────┐
# │ make ...        │ Kết quả                                             │
# ├─────────────────┼─────────────────────────────────────────────────────┤
# │ (không tham số) │ build ./server                                      │
# │ asan            │ build server có AddressSanitizer + UBSan            │
# │ test            │ build và chạy unit test                             │
# │ test-asan       │ unit test dưới sanitizer                            │
# │ check-proto     │ kiểm tra protocol.h biên dịch được theo C99         │
# │ clean           │ xoá file build và data/*.db (MẤT dữ liệu tài khoản) │
# └─────────────────┴─────────────────────────────────────────────────────┘

CC          = gcc
INCLUDES    = -I../protocol -Iinclude
CFLAGS      = -Wall -Wextra -Werror -std=c99 -D_DEFAULT_SOURCE -D_GNU_SOURCE -O2 $(INCLUDES)
ASAN_FLAGS  = -Wall -Wextra -Werror -std=c99 -D_DEFAULT_SOURCE -D_GNU_SOURCE -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer $(INCLUDES)
LDLIBS      = -lsqlite3 -lm -lssl -lcrypto

TARGET      = server
SRCS        = $(wildcard src/*.c)
LIB_SRCS    = $(filter-out src/main.c, $(SRCS))
OBJS        = $(SRCS:.c=.o)

TEST_SRC    = ../tests/test_unit_server.c
TEST_BIN    = test_unit_server
TEST_ASAN   = test_unit_server_asan

all: $(TARGET)

$(TARGET): $(OBJS)
	@if [ ! -f src/main.c ]; then \
		echo "No src/main.c yet; compiled library objects only. Run 'make test' or 'make test-asan'."; \
		exit 0; \
	fi
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

asan: CFLAGS = $(ASAN_FLAGS)
asan: clean $(TARGET)

test: $(TEST_SRC) $(LIB_SRCS)
	$(CC) $(CFLAGS) -o $(TEST_BIN) $(TEST_SRC) $(LIB_SRCS) $(LDLIBS)
	./$(TEST_BIN)

test-asan: $(TEST_SRC) $(LIB_SRCS)
	$(CC) $(ASAN_FLAGS) -o $(TEST_ASAN) $(TEST_SRC) $(LIB_SRCS) $(LDLIBS)
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 ./$(TEST_ASAN)

check-proto:
	printf '#include "protocol.h"\n' | $(CC) -Wall -Wextra -Werror -std=c99 -I../protocol -fsyntax-only -x c -
	@echo "protocol.h check OK"

clean:
	rm -f $(OBJS) $(TARGET) server_asan $(TEST_BIN) $(TEST_ASAN)
	rm -rf data/*.db data/*.db-*

.PHONY: all asan test test-asan check-proto clean
