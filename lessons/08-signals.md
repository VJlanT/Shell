# Lesson 08 — Signals (optional): Ctrl-C that does not kill your shell

> ← [Lesson 07](07-pipes.md) · [Course index](../README.md) · [Lesson 09](09-quotes-and-variables.md) →

## Quick resume

A **signal** is a small notification the kernel delivers to a process. Pressing Ctrl-C makes the terminal send `SIGINT` to the **foreground process group**, and by default `SIGINT` ends the process. Your shell is in that group, so it dies too.

The fix:

- the **shell** installs a handler (or ignores `SIGINT`) so Ctrl-C only cancels the current input line,
- the **children** get the **default** behaviour back before `execvp`, so Ctrl-C still kills `sleep 100`.

Tool: `sigaction`.

By the end of this lesson, Ctrl-C at the prompt gives a fresh prompt, Ctrl-C during `sleep 10` stops `sleep` and your shell survives.

---

## Running example

```
> sleep 10
^C                 ← sleep stops, the shell survives
> ^C
>                  ← a fresh prompt, the shell survives
```

---

## 1. What a signal is

| Signal | Number (Linux) | Typical cause | Default |
|---|---|---|---|
| `SIGINT` | 2 | Ctrl-C | terminate |
| `SIGQUIT` | 3 | Ctrl-\ | terminate + core dump |
| `SIGTERM` | 15 | `kill pid` | terminate |
| `SIGKILL` | 9 | `kill -9 pid` | terminate, **cannot be caught** |
| `SIGSEGV` | 11 | invalid memory access | terminate + core dump |
| `SIGPIPE` | 13 | write to a pipe with no reader | terminate |

A process can: **accept** the default, **ignore** the signal (`SIG_IGN`), or run **its own handler** function. `SIGKILL` and `SIGSTOP` cannot be changed.

---

## 2. Who receives Ctrl-C?

The terminal sends the signal to **every process of the foreground process group**: your shell **and** its running child.

```
 terminal ── Ctrl-C ──► foreground group
                          ├── shell (PID 100)   ← would die
                          └── sleep (PID 101)   ← dies
```

**Inheritance rules** (very important):

| After... | Handlers | Ignored signals |
|---|---|---|
| `fork` | **copied** | copied |
| `execvp` | **reset to default** | **kept ignored** |

Consequence: if the shell **ignores** `SIGINT` (`SIG_IGN`), the child inherits "ignored" and survives Ctrl-C too, so `sleep` would not stop. If the shell installs a **handler function**, `exec` resets it to default and the child dies normally.

---

## 3. `sigaction`

```c
int sigaction(int sig, const struct sigaction *act, struct sigaction *old);
```

A `struct sigaction` carries the handler (`sa_handler`), a mask (`sa_mask`) and flags (`sa_flags`). Always initialise the struct to zeros first.

**Why `sigaction` rather than `signal`:** the behaviour of `signal` differs between systems, `sigaction` is precise and portable.

### What the handler may do

A handler interrupts your code **at any point**, even in the middle of `malloc`. So it may only call **async-signal-safe** functions: essentially `write`, `_exit`, and setting a variable of type `volatile sig_atomic_t`.

⚠️ **Do not call `printf`, `malloc` or `free` in a handler.**

The usual pattern: the handler **sets a flag** (and perhaps `write`s a newline); the main loop reads the flag after the interrupted call returns.

---

## 4. Interrupting `getline`

When Ctrl-C arrives while the shell waits in `getline`, the system call is interrupted. By default (`SA_RESTART` **not** set), `getline` returns `-1` with `errno == EINTR`.

Your lesson 01 loop treats `-1` as end of input, which would **end the shell**. You must tell the two cases apart:

| `getline` returns `-1` and... | Meaning | Action |
|---|---|---|
| `errno == EINTR` | interrupted by a signal | clear the error (`clearerr(stdin)`), print a newline, show the prompt again |
| otherwise, `feof(stdin)` | Ctrl-D | leave the loop |

Option summary:

| Option | Good | Bad |
|---|---|---|
| **No `SA_RESTART`**, check `EINTR` | simple, explicit | each blocking call needs the check |
| **`SA_RESTART`** | calls restart on their own | `getline` would **not** return, so the prompt does not refresh |

**Why no `SA_RESTART` here:** you *want* the read to be interrupted so the prompt can be redrawn.

---

## 5. While a child runs

During `waitpid`, the shell receives `SIGINT` as well (it is in the group). Use the same handler: it only sets a flag, `waitpid` returns `-1` / `EINTR`, and you must **wait again** until the child has really ended. Otherwise you create a zombie and your shell prints the prompt too early.

Also look at the status from lesson 05: a child killed by `SIGINT` gives `WIFSIGNALED` with signal `2`, so status `130`. Bash prints a newline in this case so the prompt does not stick to `^C`.

---

## 6. Pitfalls

- ⚠️ **Do not `exit` in the handler.** Only set a flag.
- ⚠️ **Do not use `signal` plus `printf`** in a handler.
- ⚠️ **Do not forget the children:** if you used `SIG_IGN` in the shell, restore `SIG_DFL` in the child **before** `execvp`.
- ⚠️ **Handle `EINTR` on `waitpid`.**
- ⚠️ **Ctrl-C with an empty line** must not run the previous command again.
- ⚠️ **A global flag must be `volatile sig_atomic_t`.**
- 💡 `kill -INT <pid>` from another terminal sends the same signal. Good for testing.
- 💡 Ctrl-\ (`SIGQUIT`) should be ignored by an interactive shell too. Bonus.

---

## 7. Exercise

1. Install a `SIGINT` handler with `sigaction` that only sets a flag.
2. In the read loop: if `getline` fails with `EINTR`, print a newline, clear the flag, show the prompt again. A failure with end-of-file still ends the shell.
3. In the child: restore the default for `SIGINT` (and `SIGQUIT`) before `execvp`.
4. In `waitpid`: retry on `EINTR`.
5. Print a newline when a child was killed by a signal, and report status `128 + signal`.

### Tests to run

| Action | Expected |
|---|---|
| Ctrl-C at an empty prompt | new prompt, shell alive |
| type `abc`, then Ctrl-C | the text is dropped, new prompt |
| `sleep 10⏎` then Ctrl-C | `sleep` ends, status `130`, shell alive |
| Ctrl-D | shell ends |
| `sleep 10⏎`, then `kill -INT <shell pid>` from another terminal | shell is not killed |
| `cat⏎` then Ctrl-C | `cat` ends, shell alive |

---

## Check your understanding

1. Who exactly receives the signal when you press Ctrl-C?
2. What happens to signal handlers after `fork`? After `execvp`?
3. Why must the shell *not* use `SIG_IGN` without resetting it in the child?
4. Why can't a handler call `printf`?
5. What does `getline` return when interrupted, and how do you tell it from Ctrl-D?
6. Why retry `waitpid` on `EINTR`?
7. Which signals can never be caught?

---

## Related notes

- [03-running-a-program](03-running-a-program.md): `fork` and `execvp`.
- [05-exit-status-and-errors](05-exit-status-and-errors.md): `128 + signal`.
- [01-the-read-loop](01-the-read-loop.md): how `getline` signals end of input.

---

## What's next

In **[Lesson 09](09-quotes-and-variables.md)** (optional) you replace your simple word splitter with a real **tokenizer**: quotes keep spaces together (`echo "a  b"`), `$HOME` expands, and `$?` shows the last status.
