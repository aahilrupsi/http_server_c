CC      = clang
CFLAGS  = -Wall -Wextra -Wpedantic -std=c11

SRC     = src/main.c src/http_parser.c src/router.c
TARGET  = server

.PHONY: all debug test clean

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -O2 -o $@ $^

debug: $(SRC)
	$(CC) $(CFLAGS) -g -O0 -fsanitize=address,undefined -o $(TARGET)_debug $^

test:
	$(CC) $(CFLAGS) -g -O0 -fsanitize=address,undefined \
		src/http_parser.c tests/test_parser.c -o tests/test_parser
	./tests/test_parser

clean:
	rm -f $(TARGET) $(TARGET)_debug tests/test_parser
