# Lesson 05 — Exit status and errors

> ← [Lesson 04](04-builtins.md) · [Course index](../README.md) · [Lesson 06](06-redirections.md) →

## Quick resume

Every process ends with a small number, its **exit status**: `0` means success, anything else means failure. The parent receives it through `waitpid`. Your shell must:

1. **read** that number (`WIFEXITED`, `WEXITSTATUS`),
2. **keep** it as "the last status" (what `$?` shows in a real shell),
3. **report** failures in a consistent way (`perror`, and the right status when `execvp` fails).

By the end of this lesson, `ls /nosuchdir` makes the shell remember `2`, `exit 3` ends your shell with status `3`, and an unknown command reports an error and gives status `127`.

---

## Running example

```
> ls /nosuchdir
ls: cannot access '/nosuchdir': No such file or directory
> status
```

(`status` is not a real command: during this lesson, print the stored value however you like, for example in the prompt while you debug.) The goal: after the failing `ls`, your shell holds `2`, not `0`.

---

## 1. The status is one number in one integer

When a child ends, `waitpid` writes an `int` through its second argument. That `int` is **not** the exit code itself. It packs several facts together:

```
 status (int)
 ┌──────────────────┬───────────────┐
 │ exit code (8 bit)│ signal info   │
 └──────────────────┴───────────────┘
```

You never decode the bits by hand. You use macros:

| Macro | Question it answers |
|---|---|
| `WIFEXITED(status)` | did the child end **normally** (return from `main` or `exit`)? |
| `WEXITSTATUS(status)` | its exit code, `0` to `255` (valid only if `WIFEXITED`) |
| `WIFSIGNALED(status)` | was it **killed by a signal**? |
| `WTERMSIG(status)` | which signal |

⚠️ Calling `WEXITSTATUS` on a child killed by a signal gives garbage. Test `WIFEXITED` first.

Only the **low 8 bits** survive: `exit(256)` becomes `0`, `exit(-1)` becomes `255`.

---

## 2. The convention

| Status | Meaning |
|---|---|
| `0` | success |
| `1` | general error |
| `2` | misuse (bad arguments), used by many tools |
| `126` | command found but **not executable** |
| `127` | command **not found** |
| `128 + n` | killed by signal `n` (so `130` = Ctrl-C, `139` = segfault) |

These are not enforced by Unix. They are what bash and friends agreed on, and scripts rely on them.

---

## 3. When `execvp` fails

`execvp` only **returns** if it failed. Otherwise the child has been replaced and the line after it never runs. So the code after `execvp` in the child is exactly the failure path:

```
 child:  execvp(...)   ← if we get here, it failed
         report the error
         leave with the right status   ← NOT by returning into your shell loop
```

Which status? Look at `errno` right after the failure:

| `errno` | Situation | Status |
|---|---|---|
| `ENOENT` | no such command | `127` |
| `EACCES` | found, but not allowed to run | `126` |
| other | anything else | `1` |

⚠️ **The child must end itself** (`_exit` or `exit`). If it returns, you now have **two shells** reading the same terminal, a bug that is baffling the first time you see it.

💡 Prefer `_exit` in a child after a failed `exec`: it skips flushing stdio buffers that were **copied** from the parent, which would otherwise print text twice.

---

## 4. `perror` and error messages

`perror("text")` prints `text: <description of errno>` on **stderr**.

```
 perror("cd")   →   cd: No such file or directory
```

Rules for good messages:

- Start with the **name of the program or command** (`mysh: ...`, `cd: ...`), so the user knows who is complaining.
- Print on **stderr**, not stdout. Otherwise `mysh > out.txt` (lesson 06) would put errors in the file.
- Call `perror` **right after** the failing call. Any other library call may overwrite `errno`.

When there is no `errno` (for example "too many arguments"), use `fprintf(stderr, ...)`.

---

## 5. Where the status lives

Your shell needs one place to remember "the last status". Options:

| Option | Good | Bad |
|---|---|---|
| **Return value of `run_command`**, stored in a local in `main` | no globals, visible in signatures | must be passed along |
| **Global `int last_status`** | easy | global state, harder to follow |
| **A `struct shell` passed around** | scales to history, variables, jobs | more setup now |

**Why the return value here:** it is the same shape as lesson 04's "tell the loop to stop". Both the status and the stop request can be carried by one value or a small struct.

**When to change:** once you add variables (lesson 09) you will want a `struct` holding the status, the environment and flags.

### `exit` with an argument

`exit 3` should end the shell with status `3`. Without an argument it should use the **last status**, as bash does. Check:

- the argument is a number (`exit abc` is an error),
- there is at most one argument.

---

## 6. Pitfalls

- ⚠️ **Don't store the raw `waitpid` value as the status.** Decode it first.
- ⚠️ **Handle the signal case.** A segfaulting child must give `128 + 11`.
- ⚠️ **`waitpid` can return `-1`** (for instance, interrupted). Check it before decoding `status`.
- ⚠️ **Set the status for builtins too.** A failed `cd` is status `1`, a successful one is `0`.
- ⚠️ **Do not let the child return into the loop** after a failed `execvp`.
- ⚠️ **`errno` is only meaningful right after a failure.** Save it in a local if you must call anything in between.
- 💡 Compare with a real shell: `ls /nosuchdir; echo $?` in bash prints `2`. Your shell should agree.

---

## 7. Exercise

1. Make `run_command` return the status of the command it ran (or store it, your choice, see section 5).
2. For external commands: use `WIFEXITED` / `WEXITSTATUS`, and `WIFSIGNALED` / `WTERMSIG` (`128 + signal`).
3. In the child, if `execvp` fails: `perror`, then leave with `127`, `126` or `1` according to `errno`.
4. Builtins set the status too (`cd` fails: `1`).
5. `exit [n]`: leave the loop with `n`, or with the last status if `n` is missing. Reject non-numeric or extra arguments without leaving.
6. Return the final status from `main`.
7. Add a temporary debug print of the last status (remove it, or hide it behind a flag, when done).

### Tests to run

| Input | Expected |
|---|---|
| `ls⏎` | status `0` |
| `ls /nosuchdir⏎` | error from `ls`, status `2` |
| `nosuchcommand⏎` | error message, status `127` |
| `/etc/passwd⏎` | error (not executable), status `126` |
| `cd /nosuchdir⏎` | `cd:` error, status `1`, shell alive |
| `exit 3⏎` then `echo $?` (in the outer shell) | prints `3` |
| `exit⏎` after a failing command | outer `$?` equals the last status |
| `exit abc⏎` | error, shell **keeps running** |
| a program that segfaults | status `139` |

Run `valgrind --leak-check=full ./mysh` again, with `exit 3` as the last command.

---

## Check your understanding

1. Why does `waitpid` give an `int` instead of just the exit code?
2. What does `WEXITSTATUS` return for a child killed by Ctrl-C, and why must you check `WIFEXITED` first?
3. After `execvp`, what does it mean that the next line runs at all?
4. Why `127` for "not found" and `126` for "not executable"?
5. Why must error messages go to stderr?
6. What does `exit(300)` give to the parent?
7. What would happen if the child returned into the loop after a failed `exec`?

---

## Related notes

- [03-running-a-program](03-running-a-program.md): `fork`, `execvp`, `waitpid`.
- [04-builtins](04-builtins.md): the "stop" signal that this lesson extends with a number.

---

## What's next

In **[Lesson 06](06-redirections.md)** you learn that a program writes to "file descriptor 1" without knowing where it goes. You open a file, plug it there with `dup2`, and make `ls > out.txt` work.
