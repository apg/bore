# bore

A semantic code search tool. Like grep, but it understands that "fetch", "get", and "retrieve" mean the same thing.

```bash
$ bore "fetch user" src/
src/api/users.go:42:func GetUserByID(id string) (*User, error) {
src/api/users.go:89:func RetrieveUserProfile(ctx context.Context, uid string) (*Profile, error) {
src/db/queries.go:156:    user, err := loadUserFromCache(id)
```

## Why?

You're looking for code that fetches users. You grep for "fetch" and find nothing. The codebase uses "get". Or "load". Or "retrieve". You try each one manually.

bore does this automatically. It knows common programming synonyms and abbreviations, so `bore "fetch user"` finds `getUser`, `retrieve_user`, `loadUsers`, and so on.

## Features

- **Semantic search** - Expands query terms to synonyms and abbreviations
- **Code-aware** - Find only definitions (`--def`) or only usages (`--ref`)
- **Call graph** - See who calls a function and what it calls
- **Import tracking** - See what imports a module (`--imported-by`)
- **Tree-sitter powered** - Accurate symbol extraction using tree-sitter grammars
- **Data flow** - Trace where values come from and where they go
- **Zero dependencies** - Single binary, no runtime needed
- **Fast** - Searches directly, no indexing required for basic use
- **Grep-compatible** - Familiar flags (`-i`, `-c`, `-l`, `-A`, `-B`, `-C`)

## Installation

```bash
git clone https://github.com/apg/bore
cd bore
make
sudo make install   # installs to /usr/local/bin
```

Or just copy the `bore` binary wherever you want it.

## Usage

### Basic search

```bash
bore "search term" path/to/code/
bore "authentication" src/
bore "parse config" .
```

Multiple words are AND'ed together - all must match (or their synonyms).

### Exact matching

Don't want semantic expansion? Use `-e`:

```bash
bore -e "getString" src/    # Only matches "getString" literally
```

### Find definitions only

```bash
bore --def "UserService" src/
```

Shows only where `UserService` is defined (function definitions, class declarations, etc.), not every place it's mentioned.

### Find references only

```bash
bore --ref "validateToken" src/
```

Shows usages of `validateToken`, excluding its definition.

### Show enclosing scope

```bash
bore --scope "TODO" src/
```

Shows which function or class each match is inside:

```
src/auth.go:45:[validateToken]: // TODO: check expiration
src/auth.go:89:[refreshSession]: // TODO: handle errors
```

### Call graph

First, build an index:

```bash
bore --build src/
```

Then query relationships:

```bash
bore --callers=processPayment src/    # What calls processPayment?
bore --calls=processPayment src/      # What does processPayment call?
bore --imports src/                   # Show import dependencies per file
bore --imported-by=json src/          # What files import json?
bore --hierarchy src/                 # Show module/class structure
```

### Context lines

Same as grep:

```bash
bore -A 3 "error" src/     # 3 lines after each match
bore -B 2 "error" src/     # 2 lines before
bore -C 5 "error" src/     # 5 lines before and after
```

### Other grep-compatible flags

```bash
bore -i "error" src/       # Case insensitive
bore -c "TODO" src/        # Count matches per file
bore -l "FIXME" src/       # List filenames only
bore -v "generated" src/   # Invert match (lines NOT matching)
```

## How semantic expansion works

bore splits identifiers and expands each word:

| You search for | Also matches |
|----------------|--------------|
| `get` | `fetch`, `retrieve`, `load`, `read`, `obtain` |
| `set` | `put`, `store`, `save`, `write`, `update` |
| `delete` | `remove`, `destroy`, `drop`, `erase`, `del`, `rm` |
| `create` | `make`, `new`, `build`, `init`, `generate`, `add` |
| `error` | `err`, `exception`, `fault`, `failure` |
| `config` | `configuration`, `conf`, `cfg`, `settings`, `prefs` |
| `auth` | `authentication`, `authorization`, `login`, `signin` |
| `msg` | `message` |
| `btn` | `button` |
| `func` | `function`, `fn` |

The expansion is bidirectional - searching for "function" also finds "func" and "fn".

Common stopwords (the, a, is, to, etc.) are not expanded.

## Supported languages

Symbol extraction (call graphs, imports, hierarchy) uses [tree-sitter](https://tree-sitter.github.io/) grammars for accurate parsing. Definition/reference detection (`--def`, `--ref`) uses heuristic pattern matching.

Both are supported for:

- C / C++
- Go
- Python
- JavaScript / TypeScript
- Rust
- Java / Kotlin / Scala
- Ruby
- Swift
- OCaml
- PHP
- Lua
- Shell scripts
- C#
- Elixir
- Haskell
- Zig

Basic search works on any text file.

## Data flow analysis

Experimental feature for tracing how data moves through code:

```bash
bore --from=userId@auth.go:42 src/    # Where does userId come from?
bore --to=query@db.go:88 src/         # Where does query get used?
bore --taint src/                      # Find external input -> sensitive operation paths
```

This is intra-procedural (within functions) and best-effort.

## All options

```
Search options:
  -e, --exact        Disable semantic expansion
  -i, --ignore-case  Case insensitive
  -v, --invert       Show non-matching lines
  -r, --recursive    Search directories recursively (default)

Code analysis:
  --def              Show only definitions
  --ref              Show only references
  --scope            Show enclosing function/class

Symbol graph:
  --build            Build symbol index
  --callers=FUNC     Who calls this function?
  --calls=FUNC       What does this function call?
  --imports          Show import dependencies per file
  --imported-by=MOD  Who imports this module?
  --hierarchy        Show module structure

Data flow:
  --from=VAR@FILE:LINE   Trace where value comes from
  --to=VAR@FILE:LINE     Trace where value goes
  --taint                Find taint paths

Output:
  -c, --count        Count matches per file
  -l, --files        Show only filenames
  -n, --line-number  Show line numbers (default)
  -h, --no-filename  Hide filename prefix
  -H, --with-filename Always show filename
  -q, --quiet        Silent, just set exit code
  -A NUM             Lines after match
  -B NUM             Lines before match
  -C NUM             Lines of context
```

## Exit codes

- `0` - Found matches
- `1` - No matches found
- `2` - Error occurred

## Building

Requires only a C99 compiler:

```bash
make                    # Release build (tree-sitter enabled)
make DEBUG=1            # Debug build
make NO_TREESITTER=1    # Build without tree-sitter (pure C99)
make test               # Run unit tests
make test-all           # Run unit, integration, and end-to-end tests
make clean              # Clean build artifacts
```

Tree-sitter is enabled by default and provides accurate AST-based symbol extraction for call graphs, imports, and hierarchy. With `NO_TREESITTER=1`, these features fall back to heuristic extraction. All other features (search, def/ref, semantic expansion) work identically.

## License

BSD 2-Clause. See [LICENSE](LICENSE).

## Contributing

Issues and pull requests welcome. Keep it simple - bore is intentionally minimal.
