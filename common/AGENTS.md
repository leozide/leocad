# Code instructions

- Get explicit user approval before changing any file format, including serialized metadata, directives, and clipboard LDraw content.
- Keep the file lists in `leocad.pro` alphabetically sorted within their existing groups.
- Get Qt and std includes through the precompiled header, `lc_global.h`.
- Prefer std containers, use Qt containers where a Qt API boundary makes them useful.
- Prefer `lcstrcpy()` and `lcstrcat()` from `lc_string.h` for bounded C-string copies and concatenation. Use the array overloads when possible; avoid `strncpy()` plus manual null termination. Keep standard functions where no suitable `lc` helper exists.
- Avoid using `auto` for ordinary variable types. Template iterators, lambdas, and structured bindings may use it for readability.
- Prefer naming the type explicitly when assigning or returning a constructed value. Use `Value = Type();` or `return Type();` in place of bare brace lists.
- Do not nest ternary expressions. Use explicit branches when a choice needs another condition.
- Prefer a private static member function over a file-scope helper when the function belongs to a class and does not use instance state.
- Prefer explicit `lock()` and `unlock()` over an extra scope with `QMutexLocker` for short, straight-line critical sections that must end before the following code. Keep `QMutexLocker` for early returns, waits, or nontrivial control flow.
- Preserve existing blank lines when editing code. Insert a blank line between a variable declaration and a following `if` statement. Separate declarations from following logic and distinct logical steps with blank lines. Do not remove user-added blank lines without a specific reason.
- When adding a parameter to an existing function, update every call site explicitly instead of adding a default argument to preserve old calls.
- Use static functions and variables with prefixes instead of unnamed namespaces.

# Commit Messages

- Every nontrivial commit must have a concise subject and a descriptive body.
- Explain the problem or trigger, why the change is needed, and how the resulting behavior addresses it.
- Write for a future maintainer without access to the chat. Do not merely restate the diff or include conversational history.
- Subject-only messages are acceptable for purely mechanical changes.

# Dialog help and translations

- Follow `docs/dialog-help.md` when adding or changing dialog controls, including help text, label buddies, and Help/F1 behavior.
- Keep UI strings translatable.

# Code map

- [docs/code-map.md](../docs/code-map.md) maps features to source files, functions and test targets. Update affected entries when moving or renaming them.
- After changing Python bindings, [regenerate the API reference and editor stub](../docs/python-architecture.md#regenerate-the-python-api).
