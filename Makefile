CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
TARGET := msh
SOURCE := src/shell.c

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(SOURCE)
	$(CC) $(CFLAGS) -o $@ $<

test: $(TARGET)
	python3 -m unittest discover -s tests -v

clean:
	rm -f $(TARGET)
