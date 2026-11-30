# Lesson 06 — Redirections: `>`, `>>`, `<`

> ← [Lesson 05](05-exit-status-and-errors.md) · [Course index](../README.md) · [Lesson 07](07-pipes.md) →

## Quick resume

A program writes to **file descriptor 1** and reads from **file descriptor 0**. It does not know whether those are the terminal, a file or something else. So the shell can change where they point **in the child, after `fork` and before `execvp`**, and the program never notices.

Tools: `open` to get a file descriptor, `dup2` to plug it into 0 or 1.

By the end of this lesson, `ls -l /tmp > out.txt` writes the listing into `out.txt`, `>>` appends, and `wc -l < out.txt` reads from the file.

---

## Running example

```
> ls -l /tmp > out.txt
> wc -l < out.txt
```

The first line prints nothing on screen. The second prints the number of lines in the file.

---

## 1. File descriptors

A **file descriptor** (fd) is a small integer that a process uses to refer to an open file, terminal, pipe or socket.

| fd | Name | Default |
|---|---|---|
| `0` | standard input | keyboard |
| `1` | standard output | terminal |
| `2` | standard error | terminal |

Each process has a **table**: fd number → open file.

```
 process table
 ┌────┬──────────────────┐
 │ 0  │ terminal (input) │
 │ 1  │ terminal (output)│
 │ 2  │ terminal (error) │
 │ 3  │ (free)           │
 └────┴──────────────────┘
```

`open` returns the **lowest free number**. That fact matters in section 3.

`fork` copies this table. After `fork`, parent and child point to the **same open files**.

---

## 2. `open`

```c
int open(const char *path, int flags, mode_t mode);
```

| Redirection | Flags |
|---|---|
| `> file` | `O_WRONLY \| O_CREAT \| O_TRUNC` |
| `>> file` | `O_WRONLY \| O_CREAT \| O_APPEND` |
| `< file` | `O_RDONLY` |

- `O_TRUNC` empties the file first. `O_APPEND` writes at the end.
- `mode` (for example `0644`) is only used when the file is **created**. It is ignored otherwise, but pass it anyway when `O_CREAT` is set.
- Returns the new fd, or `-1` with `errno`.

⚠️ Forgetting `O_TRUNC` makes `>` behave strangely: an old longer file keeps its tail.

---

## 3. `dup2`

```c
int dup2(int oldfd, int newfd);
```

"Make `newfd` refer to the same open file as `oldfd`. If `newfd` was open, close it first."

```
 before                    after dup2(fd, 1)
 0 → terminal              0 → terminal
 1 → terminal              1 → out.txt
 2 → terminal              2 → terminal
 3 → out.txt (fd)          3 → out.txt (fd)
```

Now anything written to fd 1 lands in the file. But fd `3` is still open and is now a duplicate. **Close the original** (`close(fd)`) once `dup2` is done, otherwise the child keeps an unneeded descriptor open.

---

## 4. The order: fork, redirect, exec

```
 shell
   │ fork
   ├──────────────► child
   │                  │ open("out.txt", ...)
   │                  │ dup2(fd, 1); close(fd)
   │                  │ execvp("ls", ...)   ← inherits fd 1 → file
   │                  ▼
   │ waitpid         ls writes to "terminal" (fd 1) = out.txt
```

**Why in the child:** the shell must keep its own terminal. If you redirected the parent, you would have to restore it afterwards. In the child, the change dies with the process.

**When to change:** builtins (`cd`, `exit`) don't fork. A redirected builtin (`echo hi > f`) needs either a fork or a **save and restore** of the parent's fd 1 (`dup` the original first, restore with `dup2`). Choose one and be consistent.

💡 `exec` **keeps** the fd table. That is the whole trick.

---

## 5. Parsing redirections

Your `split_line` now sees `>` and `out.txt` as ordinary words. Before running the command you must:

1. **find** the redirection words,
2. **remember** the file and the mode,
3. **remove** them from `words`, so `ls` does not receive `> out.txt` as arguments.

```
 words = ["ls","-l","/tmp",">","out.txt",NULL]
                          └─────┬──────┘
                       redirection (kept aside)

 argv for ls = ["ls","-l","/tmp",NULL]
```

Design options:

| Option | Good | Bad |
|---|---|---|
| **Pre-pass over `words`** that builds a small struct (`in`, `out`, `append`) and compacts the array | simple, easy to test | tokens like `ls>out` are not split |
| **Parse while tokenising** | handles `ls>out` | the tokenizer gets complicated |

**Why a pre-pass here:** you already have `split_line`. Add a function that pulls redirections out of its result. Lesson 09 revisits the tokenizer.

**When to change:** if you want `ls>out` to work, the tokenizer must treat `>` as its own token.

Errors to catch: `>` as the **last** word (no filename), `> >`, a missing file for `<`.

---

## 6. Pitfalls

- ⚠️ **Order of operations:** `open` → `dup2` → `close` → `execvp`. Not `exec` first.
- ⚠️ **Do not leave `>` and the file name in `argv`.**
- ⚠️ **If `open` fails**, the child prints `perror` (use the file name) and ends with status `1`. It must **not** run the command.
- ⚠️ **File descriptor leak:** forgetting `close(fd)` after `dup2` is invisible until a long run.
- ⚠️ **Do not redirect the shell itself** (the parent) unless you restore it.
- ⚠️ **Several redirections:** `cmd > a > b` creates both, the last one wins. `cmd < in > out` is valid.
- 💡 Look at the real thing: `ls /proc/self/fd` shows the descriptors of the process.
- 💡 `2>` (stderr) is the same idea with fd 2. Add it as a bonus.

---

## 7. Exercise

1. After splitting, extract redirections (`<`, `>`, `>>`) into a small struct and remove them from the argument array.
2. In the child, before `execvp`: open the files, `dup2` them to 0 or 1, close the originals.
3. Failure to open: error message with the file name, status `1`, command not run.
4. Syntax errors (missing file name) are reported **without** forking.
5. Decide how to handle redirection on builtins, and write one sentence in a comment saying which option you took.
6. No leaked descriptors: check with `ls -l /proc/<pid>/fd` while the shell is running.

### Tests to run

| Input | Expected |
|---|---|
| `ls -l /tmp > out.txt⏎` | no output, file filled |
| `ls /etc >> out.txt⏎` | file **grows** |
| `wc -l < out.txt⏎` | prints a number |
| `cat < out.txt > copy.txt⏎` | `diff out.txt copy.txt` is empty |
| `ls > ⏎` | syntax error, shell alive |
| `cat < nosuchfile⏎` | `perror`, status `1` |
| `ls /nosuchdir > out.txt⏎` | error **on screen** (stderr), file empty |
| `echo hi > a > b⏎` | both files exist, text in `b` |

### Prove the theory

Add `printf("%d\n", fd)` after `open` and see that the number is `3` the first time (lowest free).

---

## Check your understanding

1. What does a program know about where its fd 1 goes?
2. Why does `open` return `3` rather than `1`?
3. What does `dup2(fd, 1)` do if fd 1 was already open?
4. Why do the redirection in the child and not the parent?
5. What happens if you forget `close(fd)` after `dup2`?
6. Why must `>` and the file name be removed from `argv`?
7. Why does `ls /nosuchdir > out.txt` still print an error on screen?

---

## Related notes

- [03-running-a-program](03-running-a-program.md): why the child can change itself without touching the parent.
- [05-exit-status-and-errors](05-exit-status-and-errors.md): status `1` on a failed `open`.

---

## What's next

In **[Lesson 07](07-pipes.md)** the "file" is another process. `pipe` gives you two descriptors, one to write into and one to read from, and you connect two children with it: `ls | wc -l`.
