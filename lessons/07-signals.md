# Lesson 07 — Signals

> ← [Pipes](06-pipes.md) · [Course index](../README.md) · [Quotes and variables](08-quotes-and-variables.md) →


Run `sleep 10` in our shell and press Ctrl-C. `sleep` stops, but so does the
shell. Press Ctrl-C at an empty prompt: the shell dies again. A real shell
survives both. In this section we find out why, and fix it.

## What a signal is

A signal is a short notification that the kernel delivers to a process. Each
one has a number and a default action, which is usually to end the process.

| Signal    | Number | Sent when                          | Default action        |
| --------- | ------ | ---------------------------------- | --------------------- |
| `SIGINT`  | 2      | you press Ctrl-C                   | end the process       |
| `SIGQUIT` | 3      | you press Ctrl-\                   | end, with a core dump |
| `SIGPIPE` | 13     | it writes to a pipe nobody reads   | end the process       |
| `SIGKILL` | 9      | `kill -9`                          | end, can't be caught  |

A process can keep the default action, ignore the signal, or run a function
of its own, called a *handler*, when the signal arrives.

## Who receives Ctrl-C

The terminal sends `SIGINT` to every process in the *foreground process
group*. Our shell and the children it starts are all in that group. So
Ctrl-C reaches the shell and `sleep`, and by default both die.

We want the shell to survive, and the child to die as usual. The way handlers
behave across `fork` and `execvp` gives us that almost for free:

| Shell's setting for `SIGINT` | After `fork`, the child has | After `execvp`, the program has |
| ---------------------------- | --------------------------- | ------------------------------- |
| a handler function           | the same handler            | **the default action**          |
| ignored (`SIG_IGN`)          | ignored                     | **still ignored**               |

`execvp` resets handlers to the default, because the handler's code is gone
with the old program. But an ignored signal stays ignored. So if the shell
ignored `SIGINT`, Ctrl-C couldn't stop `sleep` either. If the shell installs a
handler, `sleep` gets the default action and dies, and the shell runs the
handler instead of dying.

## A handler that does nothing

Our handler has an empty body. Simply having it changes two things: the shell
no longer dies on Ctrl-C, and a system call that was waiting when the signal
arrived, such as `read` inside `getline`, or `wait`, gives up and fails with
`errno` set to `EINTR` ("interrupted"). The main loop sees that and reacts:
not by stopping the loop, but by dropping the current line and showing a new
prompt.

A handler can run at any moment, even in the middle of `malloc` or `printf`
in the main code. So it may only call a short list of *async-signal-safe*
functions (`write`, `_exit`, ...), not `printf` or `malloc`. An empty handler
has nothing to get wrong, which is another good reason to keep it empty and
do the work in the main loop.

We install the handler with `sigaction`. Its `sa_flags` field could include
`SA_RESTART`, which makes interrupted system calls start again on their own.
We leave it out, because we *want* `getline` to be interrupted, so the prompt
can be redrawn.

We use the same handler for `SIGQUIT`, so that Ctrl-\ doesn't kill the shell
either.

```c
// signals.c
#include <signal.h>
#include <string.h>

#include "shell.h"

// Does nothing on purpose: see the text.
static void on_signal(int sig) {
    (void)sig;
}

void sh_setup_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  // no SA_RESTART: a signal interrupts getline and wait
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL);
}
```

Declare it in `shell.h`:

```c
// shell.h
void sh_setup_signals(void);
```

## Ctrl-C at the prompt

When Ctrl-C interrupts `getline`, it returns -1, just as it does at the end
of input. We tell the two apart with `errno`. `errno` is only set when
something fails, so we set it to 0 before calling `getline`, to be sure we
aren't reading an old value.

After an interrupted read, the `stdin` stream remembers that an error
happened, and later reads would fail at once. `clearerr` resets it.

In `main.c`, include `<errno.h>`, call `sh_setup_signals()` before the loop,
and change the `getline` check:

```c
// main.c
        errno = 0;
        if (getline(&line, &cap, stdin) == -1) {
            if (errno == EINTR) {
                // Ctrl-C at the prompt: drop the line, show a new prompt
                clearerr(stdin);
                printf("\n");
                continue;
            }
            break;
        }
```

## Ctrl-C while a command runs

While `sleep 10` runs, the shell is waiting in `wait`. Ctrl-C now reaches the
shell's handler, so `wait` fails with `EINTR`, but the child may still be
running: we must call `wait` again. When the child died from Ctrl-C, its
status is `128 + SIGINT`, which is 130. We print a newline in that case, so
the next prompt doesn't start right after the `^C` the terminal printed.

Replace `wait_children` in `run.c`, and include `<signal.h>` there for
`SIGINT`:

```c
// run.c
// Waits for every child. Returns the status of `last_pid`.
static int wait_children(pid_t last_pid) {
    int status = 1;
    int ws;
    pid_t pid;
    while (1) {
        pid = wait(&ws);
        if (pid < 0) {
            if (errno == EINTR) {
                continue;  // Ctrl-C reached the shell too: keep waiting
            }
            break;  // ECHILD: no children left
        }
        if (pid == last_pid) {
            status = status_from_wait(ws);
        }
    }
    if (status == 128 + SIGINT) {
        printf("\n");
    }
    return status;
}
```

## Trying it out

```
mysh> ^C
mysh> abc^C
mysh> sleep 10
^C
[130] mysh> cat
^C
[130] mysh> sleep 5 | sleep 5
^C
[130] mysh>                <- Ctrl-D still ends the shell
$
```

You can also send a signal from another terminal: `kill -INT <pid>` with the
shell's PID should not kill it, and `kill -INT` on a running `sleep` should.

Next section: [Quotes and variables](08-quotes-and-variables.md)
[Table of contents](../README.md#contents)
