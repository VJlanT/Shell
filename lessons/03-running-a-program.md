# Lesson 03 — Running a program

> ← [Splitting a line](02-splitting-a-line.md) · [Course index](../README.md) · [Builtins and exit status](04-builtins.md) →


We now have `["ls", "-l", "/tmp", NULL]`. To turn it into a running `ls`, a
shell uses three system calls:

1. `fork` creates a copy of the shell, called the *child*.
2. `execvp`, called in the child only, replaces the copy with `ls`.
3. `waitpid`, called in the shell (the *parent*), waits until the child has
   finished.

```
 shell (PID 100)
    │
    │ fork()
    ├──────────────────────┐
    ▼                      ▼
 shell (PID 100)        copy of the shell (PID 101)
 the parent             the child
    │                      │ execvp("ls", words)
    │                      ▼
    │                   ls (still PID 101)
    │ waitpid(101)         │
    │ ... waits ...        │ prints the listing, exits
    ◄──────────────────────┘
    │
 prints the prompt again
```

Creating a process and starting a program are two separate operations. That
looks odd at first, but it gives the shell a moment, in the child, between
the two. In [Redirections](05-redirections.md) and [Pipes](06-pipes.md) we'll
use that moment to change where the child's input and output go before the
program starts.

## `fork`: one call, two returns

```c
pid_t fork(void);
```

After a successful `fork`, two processes run the same code from the same
point. They differ only by the value `fork` returned:

| `fork` returns | You are in      | What to do                           |
| -------------- | --------------- | ------------------------------------ |
| `0`            | the child       | call `execvp`                        |
| a positive PID | the parent      | `waitpid` for that PID               |
| `-1`           | the parent only | the copy failed: report it and go on |

The child is a full copy: same variables, same open files, same current
directory. After that, changes in one process don't affect the other.

## `execvp`: replace the program

```c
int execvp(const char *file, char *const argv[]);
```

`execvp` loads a new program into the current process. The `p` means it
searches the directories in `$PATH` when `file` has no `/`, so `"ls"` becomes
`/usr/bin/ls`. The `v` means arguments come as an array, ending with `NULL`:
the exact output of `sh_split_line`.

If `execvp` succeeds, **it never returns**: the code that called it is gone,
replaced by `ls`. So any line after `execvp` only runs if it failed, for
example because the command doesn't exist. In that case the child must stop
right there. If it returned, the child would carry on with the shell's loop,
and you would end up with two shells reading the same terminal.

We stop it with `_exit` rather than `exit`. `exit` flushes the C library's
output buffers, and the child has a copy of the parent's buffers, so anything
still in them would be printed twice. `_exit` ends the process immediately.

## `waitpid`: wait for the child

```c
pid_t waitpid(pid_t pid, int *wstatus, int options);
```

`waitpid` blocks until the child with that PID ends. Without it, the prompt
would come back while `ls` is still printing, and the finished child would
stay in the process table as a *zombie* until someone collects it. For now we
pass `NULL` for `wstatus`, because we don't care how the child ended yet. We
will in the next section.

## Implementation

We add the declaration to `shell.h`:

```c
// shell.h
#ifndef SHELL_H
#define SHELL_H

char **sh_split_line(char *line);
void sh_launch(char **argv);

#endif
```

And the function in a new file:

```c
// run.c
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#include "shell.h"

void sh_launch(char **argv) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("mysh: fork");
        return;
    }
    if (pid == 0) {
        execvp(argv[0], argv);
        perror(argv[0]);
        _exit(127);
    }
    waitpid(pid, NULL, 0);
}
```

127 is the exit status shells use for "command not found". In `main.c`, we
replace the loop that printed the words with a call to `sh_launch`, skipping
empty lines:

```c
// main.c
        char **words = sh_split_line(line);
        if (words == NULL) {
            perror("mysh: malloc");
            break;
        }
        if (words[0] != NULL) {
            sh_launch(words);
        }
        free(words);
```

## Trying it out

```
mysh> ls -d /tmp
/tmp
mysh> echo hello there
hello there
mysh> nosuchcmd
nosuchcmd: No such file or directory
mysh> cd /tmp
cd: No such file or directory
mysh>
```

Our shell runs real programs. But `cd` doesn't work: there is no program
called `cd`. We fix that in the next section.

Next section: [Builtins and exit status](04-builtins.md)
[Table of contents](../README.md#contents)
