CFLAGS = -Wall -Wextra -g -I../../main -I.
TESTS = test_string_utils

.PHONY: all clean

all: $(TESTS)

%: %.c ../../main/string_utils.c
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(TESTS)
