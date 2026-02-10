# bore - Semantic Code Search Tool
# Makefile

CC ?= cc
CFLAGS ?= -O2 -std=c99 -pedantic \
          -Wall -Wextra -Werror \
          -Wshadow -Wpointer-arith -Wcast-qual -Wcast-align \
          -Wstrict-prototypes -Wmissing-prototypes -Wmissing-declarations \
          -Wredundant-decls -Wnested-externs -Wunreachable-code \
          -Wwrite-strings -Wformat=2 -Wswitch-default -Wswitch-enum \
          -Wconversion -Wsign-conversion -Wno-unused-parameter \
          -D_POSIX_C_SOURCE=200809L
LDFLAGS ?=

# Debug build
ifdef DEBUG
CFLAGS = -g -O0 -std=c99 -pedantic \
         -Wall -Wextra \
         -Wshadow -Wpointer-arith -Wcast-qual -Wcast-align \
         -Wstrict-prototypes -Wmissing-prototypes -Wmissing-declarations \
         -Wredundant-decls -Wnested-externs -Wunreachable-code \
         -Wwrite-strings -Wformat=2 -Wswitch-default -Wswitch-enum \
         -Wconversion -Wsign-conversion -Wno-unused-parameter \
         -D_POSIX_C_SOURCE=200809L -DDEBUG
endif

# Source files
SRCDIR = src
SRCS = $(SRCDIR)/main.c \
       $(SRCDIR)/search.c \
       $(SRCDIR)/tfidf.c \
       $(SRCDIR)/wordnet.c \
       $(SRCDIR)/addendum.c \
       $(SRCDIR)/split.c \
       $(SRCDIR)/patterns.c \
       $(SRCDIR)/symbols.c \
       $(SRCDIR)/dataflow.c \
       $(SRCDIR)/output.c \
       $(SRCDIR)/util.c

OBJS = $(SRCS:.c=.o)
LIBS =
TARGET = bore

# Test files
TESTDIR = test
TEST_SRCS = $(TESTDIR)/test_bore.c \
            $(SRCDIR)/split.c \
            $(SRCDIR)/addendum.c \
            $(SRCDIR)/wordnet.c \
            $(SRCDIR)/util.c
TEST_OBJS = $(TEST_SRCS:.c=.o)
TEST_TARGET = test_bore

# Installation
PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin
MANDIR = $(PREFIX)/share/man/man1

.PHONY: all clean install uninstall test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

%.o: %.c $(SRCDIR)/bore.h
	$(CC) $(CFLAGS) -c -o $@ $<

# Tests
test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TEST_TARGET): $(TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^

$(TESTDIR)/test_bore.o: $(TESTDIR)/test_bore.c $(SRCDIR)/bore.h
	$(CC) $(CFLAGS) -I$(SRCDIR) -c -o $@ $<

# Install
install: $(TARGET)
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

# Clean
clean:
	rm -f $(OBJS) $(TARGET)
	rm -f $(TEST_OBJS) $(TEST_TARGET)
	rm -f $(SRCDIR)/*.o $(TESTDIR)/*.o

# Distribution
dist: clean
	tar -czf bore-$(shell ./bore --version 2>/dev/null | cut -d' ' -f2 || echo "dev").tar.gz \
		--transform 's,^,bore/,' \
		Makefile src/ test/ tools/ data/ README.md LICENSE
