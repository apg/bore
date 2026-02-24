# bore - Semantic Code Search Tool
# Makefile

CC ?= cc

# Standard flags for bore source code (strict)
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

# Tree-sitter support (enabled by default, disable with NO_TREESITTER=1)
ifndef NO_TREESITTER
CFLAGS += -DUSE_TREESITTER

# Tree-sitter flags (relaxed for generated code)
# Use C11 for static_assert support in some scanners
TS_CFLAGS = -O2 -std=c11 -w -D_POSIX_C_SOURCE=200809L
ifdef DEBUG
TS_CFLAGS = -g -O0 -std=c11 -w -D_POSIX_C_SOURCE=200809L
endif

# Include paths
INCLUDES = -Ivendor/tree-sitter/include

# Tree-sitter core library
TS_CORE_SRC = vendor/tree-sitter/src/lib.c
TS_CORE_OBJ = vendor/tree-sitter/src/lib.o

# Grammar parsers
GRAMMAR_DIR = grammars
GRAMMAR_SRCS = $(GRAMMAR_DIR)/c/parser.c \
               $(GRAMMAR_DIR)/cpp/parser.c \
               $(GRAMMAR_DIR)/cpp/scanner.c \
               $(GRAMMAR_DIR)/go/parser.c \
               $(GRAMMAR_DIR)/python/parser.c \
               $(GRAMMAR_DIR)/python/scanner.c \
               $(GRAMMAR_DIR)/javascript/parser.c \
               $(GRAMMAR_DIR)/javascript/scanner.c \
               $(GRAMMAR_DIR)/typescript/parser.c \
               $(GRAMMAR_DIR)/typescript/scanner.c \
               $(GRAMMAR_DIR)/rust/parser.c \
               $(GRAMMAR_DIR)/rust/scanner.c \
               $(GRAMMAR_DIR)/java/parser.c \
               $(GRAMMAR_DIR)/ocaml/parser.c \
               $(GRAMMAR_DIR)/ocaml/scanner.c \
               $(GRAMMAR_DIR)/ruby/parser.c \
               $(GRAMMAR_DIR)/ruby/scanner.c \
               $(GRAMMAR_DIR)/php/parser.c \
               $(GRAMMAR_DIR)/php/scanner.c \
               $(GRAMMAR_DIR)/lua/parser.c \
               $(GRAMMAR_DIR)/lua/scanner.c \
               $(GRAMMAR_DIR)/bash/parser.c \
               $(GRAMMAR_DIR)/bash/scanner.c \
               $(GRAMMAR_DIR)/swift/parser.c \
               $(GRAMMAR_DIR)/swift/scanner.c \
               $(GRAMMAR_DIR)/kotlin/parser.c \
               $(GRAMMAR_DIR)/kotlin/scanner.c \
               $(GRAMMAR_DIR)/scala/parser.c \
               $(GRAMMAR_DIR)/scala/scanner.c \
               $(GRAMMAR_DIR)/csharp/parser.c \
               $(GRAMMAR_DIR)/csharp/scanner.c \
               $(GRAMMAR_DIR)/elixir/parser.c \
               $(GRAMMAR_DIR)/elixir/scanner.c \
               $(GRAMMAR_DIR)/haskell/parser.c \
               $(GRAMMAR_DIR)/haskell/scanner.c \
               $(GRAMMAR_DIR)/zig/parser.c

GRAMMAR_OBJS = $(GRAMMAR_SRCS:.c=.o)
endif # NO_TREESITTER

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
       $(SRCDIR)/ts_extract.c \
       $(SRCDIR)/dataflow.c \
       $(SRCDIR)/output.c \
       $(SRCDIR)/util.c

OBJS = $(SRCS:.c=.o)
LIBS =
TARGET = bore

# All objects
ifndef NO_TREESITTER
ALL_OBJS = $(OBJS) $(TS_CORE_OBJ) $(GRAMMAR_OBJS)
else
ALL_OBJS = $(OBJS)
endif

# Test files (unit tests)
TESTDIR = test
TEST_SRCS = $(TESTDIR)/test_bore.c \
            $(SRCDIR)/split.c \
            $(SRCDIR)/addendum.c \
            $(SRCDIR)/wordnet.c \
            $(SRCDIR)/util.c
TEST_OBJS = $(TEST_SRCS:.c=.o)
TEST_TARGET = test_bore

# Integration test files (needs all source except main.c)
ITESTDIR = tests
ITEST_SRC = $(ITESTDIR)/test_integration.c
ITEST_LIB_SRCS = $(SRCDIR)/search.c \
                 $(SRCDIR)/tfidf.c \
                 $(SRCDIR)/wordnet.c \
                 $(SRCDIR)/addendum.c \
                 $(SRCDIR)/split.c \
                 $(SRCDIR)/patterns.c \
                 $(SRCDIR)/symbols.c \
                 $(SRCDIR)/ts_extract.c \
                 $(SRCDIR)/dataflow.c \
                 $(SRCDIR)/output.c \
                 $(SRCDIR)/util.c
ifndef NO_TREESITTER
ITEST_OBJS = $(ITESTDIR)/test_integration.o $(ITEST_LIB_SRCS:.c=.o) $(TS_CORE_OBJ) $(GRAMMAR_OBJS)
else
ITEST_OBJS = $(ITESTDIR)/test_integration.o $(ITEST_LIB_SRCS:.c=.o)
endif
ITEST_TARGET = test_integration

# Installation
PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin
MANDIR = $(PREFIX)/share/man/man1

.PHONY: all clean install uninstall test test-integration test-e2e test-all lint

all: $(TARGET)

$(TARGET): $(ALL_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

# Bore source files (strict compilation)
$(SRCDIR)/%.o: $(SRCDIR)/%.c $(SRCDIR)/bore.h
	$(CC) $(CFLAGS) $(INCLUDES) -c -o $@ $<

ifndef NO_TREESITTER
# Tree-sitter core (relaxed compilation)
$(TS_CORE_OBJ): $(TS_CORE_SRC)
	$(CC) $(TS_CFLAGS) $(INCLUDES) -Ivendor/tree-sitter/src -c -o $@ $<

# Grammar parsers (relaxed compilation)
$(GRAMMAR_DIR)/%.o: $(GRAMMAR_DIR)/%.c
	$(CC) $(TS_CFLAGS) $(INCLUDES) -I$(GRAMMAR_DIR) -c -o $@ $<
endif # NO_TREESITTER

# Tests
test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TEST_TARGET): $(TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^

$(TESTDIR)/test_bore.o: $(TESTDIR)/test_bore.c $(SRCDIR)/bore.h
	$(CC) $(CFLAGS) -I$(SRCDIR) -c -o $@ $<

# Integration tests
test-integration: $(ITEST_TARGET)
	./$(ITEST_TARGET)

$(ITEST_TARGET): $(ITEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

$(ITESTDIR)/test_integration.o: $(ITESTDIR)/test_integration.c $(SRCDIR)/bore.h $(SRCDIR)/patterns.h $(SRCDIR)/symbols.h $(SRCDIR)/dataflow.h
	$(CC) $(CFLAGS) $(INCLUDES) -I$(SRCDIR) -c -o $@ $<

# E2E tests (requires bore binary)
test-e2e: $(TARGET)
	./$(ITESTDIR)/run_tests.sh ./$(TARGET)

# All tests
test-all: test test-integration test-e2e

# Install
install: $(TARGET)
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

# Clean
clean:
	rm -f $(OBJS) $(TARGET)
	rm -f $(TS_CORE_OBJ) $(GRAMMAR_OBJS)
	rm -f $(TEST_OBJS) $(TEST_TARGET)
	rm -f $(ITEST_OBJS) $(ITEST_TARGET)
	rm -f $(SRCDIR)/*.o $(TESTDIR)/*.o $(ITESTDIR)/*.o
	rm -f $(GRAMMAR_DIR)/*/*.o
	rm -f vendor/tree-sitter/src/*.o
	rm -rf tests/fixtures/.bore

# Static analysis
lint:
	cppcheck --enable=all --suppress=missingIncludeSystem \
		--suppress=unusedFunction --suppress=unmatchedSuppression \
		-I$(SRCDIR) $(INCLUDES) $(SRCS)

# Distribution
dist: clean
	tar -czf bore-$(shell ./bore --version 2>/dev/null | cut -d' ' -f2 || echo "dev").tar.gz \
		--transform 's,^,bore/,' \
		Makefile src/ test/ tools/ data/ README.md LICENSE
