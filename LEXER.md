# Swan lexer

The Swan lexer is a stateful C++17 frontend component. It produces the basicc::Token stream consumed directly by the parser.

## Layout contract

- Every stream ends with one EndOfFile token.
- Physical line endings produce Newline tokens outside parenthesized and bracketed expressions.
- Indented blocks produce Indent and Dedent.
- Blank and comment-only lines do not alter indentation.
- Indentation must return to an earlier indentation level. Mixed tabs and spaces on a non-blank line are diagnosed.
- Parentheses and square brackets are balanced and checked. Curly braces are rejected because Swan uses indentation-delimited blocks.
- A colon is rejected. Swan syntax does not use colon separators.
- Token locations use zero-based UTF-8 byte offsets and one-based line/column positions.

## Keyword vocabulary

The lexer recognizes the current Swan vocabulary:

fn, return, async, await, let, var, const, struct, enum, root, class, if, else, match, case, guard, for, while, in, break, continue, as, is, upto, true, false, none, pass, try, init, deinit, null, throw, rethrow, catch, then, alloc, public, private, bool, int, float, union, switch, operator, extern, static, inline, thread_fn, new, cast, type, namespace, export, import, not, final, pre, post.

none maps to the same Boolean-false token as false. The standalone ? token is also parsed as Boolean false. null remains a distinct token.

Lexical recognition does not imply that every keyword has complete parser, semantic-analysis, or IR support yet.

## Literals and operators

The lexer supports decimal, hexadecimal, binary, and octal integer forms; decimal and hexadecimal floating-point forms; escaped, raw, and multiline strings; nested block comments; line comments; Unicode identifiers; and source-positioned diagnostics for malformed input.

Parentheses and square brackets remain available for calls, grouping, arrays, and indexing. The operator vocabulary includes arithmetic, assignment, comparison, logical, bitwise, shift, range, member, optional-access, and custom-operator tokens. The parser and semantic analyzer determine which forms have complete language behavior.
