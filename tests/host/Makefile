CFLAGS = -Wall -Wextra -g -I../../main -I.
TESTS = test_string_utils test_form_field

.PHONY: all clean

all: $(TESTS)

%: %.c ../../main/string_utils.c
	$(CC) $(CFLAGS) -o $@ $^

test_form_field: test_form_field.c ../../main/form_field.c
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(TESTS)
