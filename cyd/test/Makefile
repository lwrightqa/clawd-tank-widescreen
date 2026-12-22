# Host unit tests for the CYD buddy protocol parser. Needs only gcc and make.
CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -g -fsanitize=address,undefined
CJSON_DIR := ../../simulator/cjson

test: test_buddy_proto
	./test_buddy_proto

test_buddy_proto: test_buddy_proto.c ../main/buddy_proto.c $(CJSON_DIR)/cJSON.c
	$(CC) $(CFLAGS) -I../main -I$(CJSON_DIR) $^ -o $@

clean:
	rm -f test_buddy_proto

.PHONY: test clean
