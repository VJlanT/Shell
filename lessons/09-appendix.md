# Lesson 09 — Appendix: other designs, and what to build next

> ← [Quotes and variables](08-quotes-and-variables.md) · [Course index](../README.md)


At each step of this tutorial we picked one way to do things. This appendix
lists the main alternatives, when you might prefer them, and the limits of
the shell we built.

## Reading a line

| Function               | Problem                                                        |
| ---------------------- | -------------------------------------------------------------- |
| `scanf("%s", buf)`     | stops at the first space, and can overflow `buf`               |
| `gets(buf)`            | can't know the size of `buf`; removed from the C standard      |
| `fgets(buf, n, stdin)` | safe, but a line longer than `n` is cut and you handle the rest |
| `getline`              | grows its buffer as needed (our choice)                        |

To support arrow keys, history and line editing, a shell must read one key at
a time with `read`, and switch the terminal out of line mode with `termios`.
That's a project of its own. The usual shortcut is the GNU `readline`
library.

## Splitting a line

We split in place, writing `'\0'` over separators, because the words were
only needed until the next line. Two alternatives:

- `strtok` does the same thing, but keeps hidden state between calls in a
  static variable, which makes bugs hard to find.
- Copying each word into its own allocation lets words outlive the line, for
  example to keep a history. It costs one allocation per word. The tokenizer
  in [Quotes and variables](08-quotes-and-variables.md) ends up doing this
  anyway, because removing quotes and expanding variables create new text.

## Builtins with redirections

We run a lone builtin in the shell itself, and save and restore fd 0 and 1
around its redirections. The alternative is to fork whenever a builtin has a
redirection. That's simpler, but then `cd /tmp > log` would change the
child's directory, not the shell's.

## Pipes: all at once, or one at a time

We create each pipe just before forking the command that writes to it, and
keep only the previous read end. The alternative is to create all `n - 1`
pipes first, then fork every command, and have each child close every pipe
descriptor except its two. That's easier to picture, but each child has to
close `2 × (n - 1)` descriptors, and a long pipeline can run into the limit on
open files.

## Signals: ignore or handle

We install an empty handler instead of ignoring `SIGINT` with `SIG_IGN`,
because an ignored signal stays ignored after `execvp`, so Ctrl-C would no
longer stop the child. If you do ignore signals in the shell, each child must
restore `SIG_DFL` before calling `execvp`.

## Known limits of `mysh`

- **Quoted operators.** Tokens are plain strings, so the parser can't tell a
  real `>` from a quoted `">"`. The fix is to return tokens as a struct with
  a type, such as `{TOKEN_WORD, "..."}` or `{TOKEN_REDIRECT_OUT, ">"}`, and
  have the parser check the type instead of the text.
- **Several output redirections.** In `cmd > a > b`, only `b` is created.
  Other shells open `a` too. A list of redirections per command, applied in
  order, would fix that.
- **`2>` and `2>&1`.** Only stdin and stdout can be redirected. Adding fd 2 is
  the same `open` and `dup2` with target 2.
- **Unclosed quotes** are a syntax error. Interactive shells print a `>`
  prompt and wait for the rest of the line.
- **`exit abc`** exits with status 0, because `atoi` returns 0 for text that
  isn't a number. `strtol` lets you detect that and report an error.

## Ideas to go further

- More builtins: `pwd`, `echo`, `export` and `unset` (with `setenv` and
  `unsetenv`), `env`. Each one is a function and a line in the table in
  `builtins.c`.
- Command lists: `;`, `&&` and `||`, which run the next command depending on
  the status of the previous one.
- `~` expansion, and wildcards such as `*.c` with `glob`.
- Background jobs with `&`: don't wait for the child, and collect it later
  when a `SIGCHLD` signal arrives.
- Here-documents: `cat << EOF`.

Each of these builds on ideas from the earlier sections.

[Table of contents](../README.md#contents)
