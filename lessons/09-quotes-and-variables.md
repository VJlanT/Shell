# Lesson 09 — Quotes and variables (optional)

> ← [Lesson 08](08-signals.md) · [Course index](../README.md)

## Quick resume

Splitting on spaces (lesson 02) cannot handle `echo "a  b"`: the user wants **one** argument with two spaces inside. The shell needs a small **state machine** that walks the line character by character and knows whether it is inside quotes. A second pass replaces `$NAME` with the value of an environment variable and `$?` with the last status.

By the end of this lesson, `echo "hello   world"` prints the spaces, `echo '$HOME'` prints `$HOME` literally, `echo "$HOME"` prints your home directory, and `echo $?` prints the last status.

---

## Running example

```
> echo "a  b" 'c $HOME' "$HOME" $?
a  b c $HOME /home/you 0
```

The tokenizer must produce **four** words after `echo`:

```
 ["echo", "a  b", "c $HOME", "/home/you", "0", NULL]
```

---

## 1. Why a state machine

At each character you must answer: *am I inside quotes, and which kind?* Three states are enough:

```
                 ' (open)                  " (open)
   ┌──────────┐ ─────────► ┌──────────┐   ┌──────────┐ ◄── from NORMAL
   │  NORMAL  │            │ IN_SINGLE│   │ IN_DOUBLE│
   └──────────┘ ◄───────── └──────────┘   └──────────┘
        ▲        ' (close)                      │
        └───────────────────────────────────────┘
                         " (close)
```

| State | Space | `'` | `"` | `$` |
|---|---|---|---|---|
| NORMAL | ends the word | enter IN_SINGLE | enter IN_DOUBLE | expand |
| IN_SINGLE | ordinary char | leave | ordinary char | **ordinary char** |
| IN_DOUBLE | ordinary char | ordinary char | leave | expand |

The quote characters themselves are **removed**: `"a b"` becomes the 3 characters `a b`.

An unclosed quote (`echo "abc`) is a **syntax error**. Real shells wait for more input. Yours can simply print an error.

---

## 2. Adjacent pieces form one word

```
 echo "a"b'c'   →   ["echo", "abc"]
```

A word ends only on an **unquoted space** (or an operator). So the tokenizer builds the current word piece by piece, instead of cutting the input in slices.

Design options:

| Option | Good | Bad |
|---|---|---|
| **Build the word in a growing buffer** | handles quotes and expansion in one pass | needs a small dynamic string |
| **Cut slices with pointers into `line`** | no copies | cannot remove quotes or insert expansions |

**Why a growing buffer here:** expansion changes the length of the text, so slices of the original line are not enough.

**When to change:** if you only ever split, pointers into the line are cheaper.

Operators (`|`, `<`, `>`, `>>`) are their own tokens **outside quotes** and plain text inside. This also solves `ls>out` from [lesson 06](06-redirections.md).

An empty quoted string `""` is still a word (empty). Distinguish "empty word" from "no word".

---

## 3. Expansion

| Text | Replaced by |
|---|---|
| `$NAME` | `getenv("NAME")`, or empty if unset |
| `$?` | the last status ([lesson 05](05-exit-status-and-errors.md)) as text |
| `$` alone, or before a space/quote | a literal `$` |

A variable name is made of letters, digits and `_`, and **cannot start with a digit**. Stop the name at the first other character: in `$HOME/bin`, the name is `HOME`.

Do **not** expand inside single quotes. Do expand inside double quotes.

Cost: still **O(n)** over the line length, since each character is looked at once (plus the `getenv` lookups).

⚠️ `getenv` returns a pointer into the environment. **Copy** the value into your word buffer, never keep or free that pointer.

⚠️ Remember to turn the status number into a string, and handle `$?` before the generic name rule.

---

## 4. Memory plan

Every word is now **allocated** (not a pointer into `line`). So freeing `words` is no longer enough:

```
 words ──► ┌───┬───┬───┬────┐
           │ ● │ ● │ ● │NULL│
           └─┼─┴─┼─┴─┼─┴────┘
             ▼   ▼   ▼
           "echo" "a  b" "/home/you"    ← each one malloc'd
```

You need a function that frees **every word, then the array**. Write it now and use it on every exit path, including a syntax error halfway through the tokenizer: whatever you allocated before the error must be freed.

Split the work in functions: `next_token`, `append_char`, `expand_variable`, `free_words`. Each should fit on a screen.

---

## 5. Pitfalls

- ⚠️ **Quotes are removed, but only the matching ones.** `"it's"` keeps the apostrophe.
- ⚠️ **No expansion in single quotes.**
- ⚠️ **Empty words:** `""` gives an empty argument, an unset `$VAR` outside quotes gives **no** word at all in bash (you can simplify, but decide and document).
- ⚠️ **Leaks on error paths.**
- ⚠️ **Do not modify `line` in place** if you also need it afterwards.
- ⚠️ **`$` at the end of the line** must not read past the `\0`.
- ⚠️ **Buffer growth:** when the word buffer is full, double it (`realloc`), amortised **O(1)** per character.
- 💡 Print the tokens between `[` and `]` while debugging, so spaces are visible.
- 💡 Compare with `bash -c 'printf "[%s]\n" ...'` using the same input.

---

## 6. Exercise

1. Replace `split_line` with a tokenizer based on the three states.
2. Support single quotes, double quotes, and adjacent pieces forming one word.
3. Treat `|`, `<`, `>`, `>>` as separate tokens outside quotes.
4. Expand `$NAME` and `$?` outside and inside double quotes, never inside single quotes.
5. Report unclosed quotes without crashing or leaking.
6. Write `free_words` and use it everywhere.
7. Keep your existing lessons' behaviour: all previous tests must still pass.

### Tests to run

| Input | Expected words |
|---|---|
| `echo a b` | `echo`, `a`, `b` |
| `echo "a  b"` | `echo`, `a  b` |
| `echo 'a  b'` | `echo`, `a  b` |
| `echo "a"b'c'` | `echo`, `abc` |
| `echo '$HOME'` | `echo`, `$HOME` |
| `echo "$HOME"` | `echo`, your home |
| `echo $HOME/bin` | `echo`, `/home/you/bin` |
| `ls nosuchdir⏎` then `echo $?` | `2` |
| `echo "abc⏎` | syntax error, shell alive |
| `ls>out.txt⏎` | works like `ls > out.txt` |
| `echo ""⏎` | an empty line |

Run `valgrind --leak-check=full ./mysh` with several of these, including the syntax error.

---

## Check your understanding

1. Why can't `strtok` on spaces handle `"a  b"`?
2. In which states is `$` expanded?
3. Why does `echo "a"b` give one word?
4. What marks the end of a variable name in `$HOME/bin`?
5. Why must you copy the result of `getenv`?
6. What must `free_words` free, and in which order?
7. Which operations in the tokenizer are amortised `O(1)`, and why?

---

## Related notes

- [02-splitting-a-line](02-splitting-a-line.md): the simple splitter this lesson replaces.
- [05-exit-status-and-errors](05-exit-status-and-errors.md): where `$?` comes from.
- [06-redirections](06-redirections.md): `>` as its own token.

---

## What's next

You have a working shell. Ideas to continue on your own:

- builtins `echo`, `pwd`, `export`, `unset`, `env` (use a table, see [lesson 04](04-builtins.md) §6),
- `&&`, `||` and `;`,
- command history and line editing (`readline`),
- wildcards (`*.c`) and `~` expansion,
- background jobs (`&`) and `SIGCHLD`.

Each one reuses a concept from this course.
