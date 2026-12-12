# Lesson 04 — Builtins and exit status

> ← [Running a program](03-running-a-program.md) · [Course index](../README.md) · [Redirections](05-redirections.md) →


## Why `cd` can't be a program

The current directory belongs to each process. A child can change its own
directory, but never its parent's. So even if a `cd` program existed (some
systems do ship one, at `/usr/bin/cd`), running it would go like this: fork a
child, the child changes *its* directory, the child exits, and the shell is
still where it was.

The only way to change the shell's directory is to call `chdir` inside the
shell process itself, without forking. Commands that run inside the shell like
this are called *builtins*. `exit` is one too: it has to stop the shell's own
loop.

## Shell state

Builtins need to change things in the shell: `exit` must stop the loop. And
as we'll see below, the shell needs to remember the status of the last
command. We keep both in a struct that we pass to the code that needs it,
instead of using global variables:

```c
// shell.h
#ifndef SHELL_H
#define SHELL_H

typedef struct {
    int last_status;
    int should_exit;
} sh_state;

typedef int (*sh_builtin_fn)(sh_state *sh, char **argv);

char **sh_split_line(char *line);
sh_builtin_fn sh_find_builtin(const char *name);
int sh_execute(sh_state *sh, char **argv);

#endif
```

`sh_builtin_fn` is a pointer to a function that takes the state and the
words, and returns an exit status. Every builtin has this shape.

## The builtins

`cd` with no argument goes to `$HOME`, as in other shells. If `chdir` fails,
we print why and return status 1, and the shell keeps running in the same
directory.

`exit` sets the flag and returns the status the shell should exit with: the
number given as argument, or the last status if there is none. Exit statuses
are a single byte, so we keep the low 8 bits, as other shells do.

We keep the builtins in a table. Adding a builtin later is one function plus
one line in the table.

```c
// builtins.c
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "shell.h"

static int builtin_cd(sh_state *sh, char **argv) {
    (void)sh;
    const char *dir = argv[1];
    if (dir == NULL) {
        dir = getenv("HOME");
        if (dir == NULL) {
            fprintf(stderr, "cd: HOME not set\n");
            return 1;
        }
    } else if (argv[2] != NULL) {
        fprintf(stderr, "cd: too many arguments\n");
        return 1;
    }
    if (chdir(dir) < 0) {
        fprintf(stderr, "cd: %s: %s\n", dir, strerror(errno));
        return 1;
    }
    return 0;
}

static int builtin_exit(sh_state *sh, char **argv) {
    sh->should_exit = 1;
    if (argv[1] == NULL) {
        return sh->last_status;
    }
    return atoi(argv[1]) & 0xff;
}

static const struct {
    const char *name;
    sh_builtin_fn fn;
} builtins[] = {
    {"cd", builtin_cd},
    {"exit", builtin_exit},
};

sh_builtin_fn sh_find_builtin(const char *name) {
    size_t count = sizeof(builtins) / sizeof(builtins[0]);
    for (size_t i = 0; i < count; i++) {
        if (strcmp(name, builtins[i].name) == 0) {
            return builtins[i].fn;
        }
    }
    return NULL;
}
```

`(void)sh;` tells the compiler that `cd` doesn't use its `sh` parameter on
purpose. Without it, `-Wextra` warns about an unused parameter.

## Exit status

Every process ends with a number between 0 and 255: its *exit status*. 0 means
success, anything else means failure. Scripts depend on it (`make && ./mysh`
only runs `./mysh` if `make` returned 0), and other shells show it with
`echo $?`.

The `wstatus` that `waitpid` fills in is not the exit status itself. It packs
several facts into one `int`, and we read them with macros:

| Macro                  | Meaning                                         |
| ---------------------- | ----------------------------------------------- |
| `WIFEXITED(ws)`        | the child ended normally, by `exit` or `return` |
| `WEXITSTATUS(ws)`      | its exit status (only valid if `WIFEXITED`)     |
| `WIFSIGNALED(ws)`      | the child was killed by a signal                |
| `WTERMSIG(ws)`         | which signal                                    |

Shells follow a convention for the cases where the program didn't choose its
own status:

| Status    | Meaning                                                   |
| --------- | --------------------------------------------------------- |
| `126`     | the command was found but could not be executed           |
| `127`     | the command was not found                                 |
| `128 + n` | killed by signal `n`: 130 for Ctrl-C, 139 for a segfault  |

When `execvp` fails, `errno` tells us why: `ENOENT` means not found. But
`errno` only describes the last failed call, and `fprintf` may change it. So
we save it in a local variable right after `execvp`, before printing anything.

We rewrite `run.c`. `sh_launch` becomes a private `launch` that returns the
status, and `sh_execute` decides between a builtin and a program:

```c
// run.c
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "shell.h"

static int status_from_wait(int ws) {
    if (WIFEXITED(ws)) {
        return WEXITSTATUS(ws);
    }
    if (WIFSIGNALED(ws)) {
        return 128 + WTERMSIG(ws);
    }
    return 1;
}

static int launch(char **argv) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("mysh: fork");
        return 1;
    }
    if (pid == 0) {
        execvp(argv[0], argv);
        int err = errno;  // save it: fprintf may change errno
        fprintf(stderr, "mysh: %s: %s\n", argv[0], strerror(err));
        _exit(err == ENOENT ? 127 : 126);
    }
    int ws;
    if (waitpid(pid, &ws, 0) < 0) {
        perror("mysh: waitpid");
        return 1;
    }
    return status_from_wait(ws);
}

int sh_execute(sh_state *sh, char **argv) {
    sh_builtin_fn builtin = sh_find_builtin(argv[0]);
    if (builtin != NULL) {
        return builtin(sh, argv);
    }
    return launch(argv);
}
```

Error messages go to `stderr`, not `stdout`. Once we add redirections,
`ls > out.txt` must still show errors on the screen instead of hiding them in
the file.

## The main loop

`main` now owns the state. It loops until a builtin sets `should_exit`, and
exits with the last status. To see statuses while we test, the prompt shows
the last one when it isn't 0:

```c
// main.c
#include <stdio.h>
#include <stdlib.h>

#include "shell.h"

int main(void) {
    sh_state sh = {0, 0};
    char *line = NULL;
    size_t cap = 0;

    while (!sh.should_exit) {
        if (sh.last_status != 0) {
            printf("[%d] ", sh.last_status);
        }
        printf("mysh> ");
        fflush(stdout);
        if (getline(&line, &cap, stdin) == -1) {
            break;
        }
        char **words = sh_split_line(line);
        if (words == NULL) {
            perror("mysh: malloc");
            break;
        }
        if (words[0] != NULL) {
            sh.last_status = sh_execute(&sh, words);
        }
        free(words);
    }
    free(line);
    return sh.last_status;
}
```

## Trying it out

```
mysh> cd /tmp
mysh> pwd
/tmp
mysh> cd /nope
cd: /nope: No such file or directory
[1] mysh> nosuch
mysh: nosuch: No such file or directory
[127] mysh> /etc/passwd
mysh: /etc/passwd: Permission denied
[126] mysh> false
[1] mysh> cd
mysh> pwd
/home/you
mysh> exit 3
$ echo $?
3
```

Next section: [Redirections](05-redirections.md)
[Table of contents](../README.md#contents)
