# Lesson 07 — Pipes: `ls | wc -l`

> ← [Lesson 06](06-redirections.md) · [Course index](../README.md) · [Lesson 08](08-signals.md) →

## Quick resume

A **pipe** is a one-way channel in the kernel with two ends: you write into one end, and another process reads from the other. `pipe()` creates it and gives you **two file descriptors**. To run `ls | wc -l`, the shell:

1. creates the pipe,
2. forks **two** children,
3. plugs the **write end** into fd 1 of the left child and the **read end** into fd 0 of the right child (with `dup2`, as in lesson 06),
4. **closes every copy** of both ends it no longer needs,
5. waits for **both** children.

By the end of this lesson, `ls -l /tmp | wc -l` prints a number, and `cat file | grep x | wc -l` works too.

---

## Running example

```
> ls -l /tmp | wc -l
```

---

## 1. `pipe()`

```c
int pipe(int fds[2]);
```

| Index | Role |
|---|---|
| `fds[0]` | **read** end |
| `fds[1]` | **write** end |

Mnemonic: 0 is "input" like stdin, 1 is "output" like stdout. Returns `0`, or `-1` on error.

```
   writer                      reader
   ┌────────┐   fds[1] ──►┌────────────┐──► fds[0]   ┌────────┐
   │   ls   │─────────────│ kernel buf │─────────────│   wc   │
   └────────┘             └────────────┘             └────────┘
```

The buffer has limited size (often 64 KiB). If the writer fills it, the writer **blocks** until the reader consumes. If the buffer is empty, the reader blocks until data arrives **or until all write ends are closed**.

---

## 2. End of file is a closing event

The reader (`wc`) knows the data is finished when `read` returns `0`. That happens **only when every write end of the pipe is closed**, in **every** process that has a copy.

After `fork`, the fd table is copied, so a pipe created before the fork has **its ends open in the shell and in both children**. That is four or six copies to close. If one write end survives anywhere (usually in the shell), `wc` waits forever and your shell hangs.

This is the most common bug in this lesson.

---

## 3. The recipe for two commands

```
 shell
   │ pipe(fds)
   │ fork ───────────────► child A (left: ls)
   │                         dup2(fds[1], 1)
   │                         close(fds[0]); close(fds[1])
   │                         execvp("ls", ...)
   │ fork ───────────────► child B (right: wc)
   │                         dup2(fds[0], 0)
   │                         close(fds[0]); close(fds[1])
   │                         execvp("wc", ...)
   │ close(fds[0]); close(fds[1])      ← the shell too!
   │ waitpid(A); waitpid(B)
```

Checklist by process:

| Process | Keeps | Closes |
|---|---|---|
| shell | nothing | both ends, right after the **second** fork |
| left child | write end as fd 1 | both originals after `dup2` |
| right child | read end as fd 0 | both originals after `dup2` |

---

## 4. More than two commands

For `a | b | c` you need `n - 1` pipes. Child `i` reads from pipe `i-1` and writes into pipe `i`.

```
 a ──pipe0──► b ──pipe1──► c
```

Two ways to organise it:

| Option | How | Good | Bad |
|---|---|---|---|
| **All pipes up front** | create `n-1` pipes, fork all, each child closes **all** pipes except its two | easy to reason about | many descriptors to close in each child |
| **One pipe at a time** | in a loop: keep `prev_read`, make a new pipe, fork, close what you no longer need | few open fds at any moment | the loop state is trickier |

**Why one at a time here:** the shell never holds more than three pipe-related descriptors, so a long pipeline does not exhaust the fd limit.

**When to change:** for short pipelines, creating all pipes first is shorter to write.

Complexity: `n` commands cost `n` forks and `n - 1` pipes, so **O(n)** system calls.

---

## 5. Waiting and the status

Wait for **all** children, otherwise zombies accumulate. In bash, the status of a pipeline is the status of its **last** command (`ls /nosuch | wc -l` gives `0`).

Parsing: split the line at `|` words into several `words` arrays (one per command), then apply lesson 06's redirection extraction to **each** of them. `cat < in | wc > out` is valid.

Builtins in a pipeline run in a **child**, so `cd /tmp | cat` does **not** change your directory. Real shells behave the same way. This is where you notice why [lesson 04](04-builtins.md) needed them to stay in the parent.

---

## 6. Pitfalls

- ⚠️ **The shell must close both ends**, or the right child never sees EOF.
- ⚠️ **Each child must close both ends** after its `dup2`.
- ⚠️ **Order matters:** create the pipe **before** forking, otherwise the children have different pipes.
- ⚠️ **Do not `waitpid` for the left child before starting the right one.** If the pipe fills up, the left blocks, and your shell waits for it forever (deadlock).
- ⚠️ **`|` at the start or the end** (`| ls`, `ls |`) is a syntax error, report it without forking.
- ⚠️ **Do not leak pipe fds on a failed `fork`.** Close what you opened.
- 💡 Debug a hang with `ls -l /proc/<pid>/fd`: look for pipe entries that should be gone.
- 💡 `yes | head -n 1` ends instantly. `yes` is killed by `SIGPIPE` when the reader is gone. Try it.

---

## 7. Exercise

1. Split the line at `|` into a list of commands (an array of `char **`).
2. For two commands, implement the recipe in section 3.
3. Generalise to `n` commands (section 4).
4. Wait for all children. Return the status of the **last** one.
5. Apply redirections per command.
6. Syntax errors without forking.
7. No descriptor left open at the end of each pipeline.

### Tests to run

| Input | Expected |
|---|---|
| `ls -l /tmp \| wc -l⏎` | a number |
| `cat /etc/passwd \| grep root \| wc -l⏎` | a small number |
| `yes \| head -n 3⏎` | `y y y` and the prompt returns |
| `ls /nosuchdir \| wc -l⏎` | error on screen, then `0` |
| `echo hi \| cat > out.txt⏎` | `out.txt` contains `hi` |
| `ls \|⏎` | syntax error, shell alive |
| `cd /tmp \| cat⏎` then `pwd⏎` | directory **unchanged** |
| `sleep 1 \| sleep 1⏎` | takes about 1 second, not 2 |

The last one proves that both commands run **at the same time**.

---

## Check your understanding

1. Which end of `pipe(fds)` do you write into?
2. When does the reader get end-of-file?
3. Why must the shell close its copies?
4. What happens if the left child never closes `fds[0]`? Does the reader notice?
5. Why can't you `waitpid` the left child before forking the right one?
6. How many pipes does `a | b | c | d` need?
7. Why does `cd | cat` not change the directory?

---

## Related notes

- [06-redirections](06-redirections.md): `dup2` and the order fork → redirect → exec.
- [05-exit-status-and-errors](05-exit-status-and-errors.md): the status of the last command.
- [04-builtins](04-builtins.md): why builtins in a pipeline run in a child.

---

## What's next

In **[Lesson 08](08-signals.md)** (optional) you press Ctrl-C and discover that it kills your shell too. You learn what a **signal** is, who receives it, and how the shell can ignore it while the child still dies.
