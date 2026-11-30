# Parser integration

The parser uses the existing lexer interface directly:
- basicc::Lexer and basicc::LexResult from basicc/Lexer.hpp
- basicc::Token and basicc::TokenKind from basicc/Token.hpp

Construct a lexer, call tokenize(), then pass its token vector to
basicc::parser::Parser. The lexer emits Newline, Indent, Dedent, and EndOfFile.
No second tokenizer or token conversion layer is needed.

The parser recognizes the Kw-prefixed keyword token names and AndAnd, OrOr,
and Bang operator tokens. It also handles command-style calls such as
log: Hello, World! by collecting the rest of the logical line as one string
argument.
