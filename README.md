# Argon

Argon is an indentation-based, statically typed programming language for building applications and systems software. Its compiler is **`argonc`**, and source files use the **`.argon`** extension.

## Why choose Argon?

- **Readable source:** indentation defines blocks, making control flow clear without braces or redundant terminators.
- **A typed foundation:** parsing, semantic analysis, typed intermediate representations, and verification are distinct compiler stages.
- **Ownership-aware execution:** lifetime analysis, borrowing, and deterministic cleanup are built into the compiler architecture.
- **Structured optimization:** transformations operate on explicit representations and are checked at stage boundaries.
- **Native-code direction:** an LLVM-based backend targets native machine code and executable output.
- **Application and systems scope:** Argon is designed to support application interfaces alongside performance-sensitive components.

## Compiler

```sh
argonc program.argon
argonc --version
argonc --help
```

The lexer utility is `argon-lex`.

## Development status

Argon is actively developed. The repository includes its lexer, parser, semantic analysis, typed intermediate representations, ownership and lifetime planning, optimization stages, LLVM backend, runtime, and UI foundations. Some planned compiler stages and production guarantees remain under development.

## Learning

See [LEARNING_GUIDE.md](LEARNING_GUIDE.md) for language syntax, compiler architecture, libraries, and examples.
