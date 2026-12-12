# Lesson 05 — Redirections

> ← [Builtins and exit status](04-builtins.md) · [Course index](../README.md) · [Pipes](06-pipes.md) →


```
mysh> ls -l /tmp > out.txt
mysh> wc -l < out.txt
```

A program writes its output to file descriptor 1 and reads its input from
file descriptor 0. It doesn't know or care whether those are the terminal, a
file or something else. So a shell can change where they point in the child,
after `fork` and before `execvp`, and the program never notices.

## File descriptors

Each process has a table that maps small numbers to open files:

```
 fd  points to
 0   terminal (input)
 1   terminal (output)
 2   terminal (errors)
 3   (free)
```

`fork` copies this table into the child, and `execvp` keeps it. That's the
whole trick: whatever the child has as fd 1 when it calls `execvp`, the new
program uses as its standard output.

## `open` and `dup2`

`open` opens a file and returns a new file descriptor: the lowest free
number, so usually 3.

```c
int open(const char *path, int flags, mode_t mode);
```

| Redirection | Flags                            |
| ----------- | -------------------------------- |
| `< file`    | `O_RDONLY`                       |
| `> file`    | `O_WRONLY \| O_CREAT \| O_TRUNC`  |
| `>> file`   | `O_WRONLY \| O_CREAT \| O_APPEND` |

`O_CREAT` creates the file if it doesn't exist, with the permissions given in
`mode` (`0644`: you can read and write, others can read). `O_TRUNC` empties
it first; `O_APPEND` writes at the end.

`dup2` makes one descriptor point to the same file as another:

```c
int dup2(int oldfd, int newfd);
```

```
 before                    after dup2(3, 1)          after close(3)
 0  terminal               0  terminal               0  terminal
 1  terminal               1  out.txt                1  out.txt
 2  terminal               2  terminal               2  terminal
 3  out.txt                3  out.txt                3  (free)
```

After `dup2`, the file is open twice, as fd 1 and fd 3. We close fd 3: the
program doesn't need it, and a forgotten descriptor would stay open for the
program's whole life.

## Representing a command

`sh_split_line` gives us `["ls", "-l", "/tmp", ">", "out.txt", NULL]`. `ls`
must not see `>` and `out.txt` as arguments, so we take them out, and keep
the file names aside in a struct:

```c
// shell.h
typedef struct {
    char **argv;   // program and arguments, NULL-terminated
    char *in;      // file for `<`, or NULL
    char *out;     // file for `>` or `>>`, or NULL
    int append;    // 1 for `>>`, 0 for `>`
} sh_command;
```

Add it to `shell.h` after `sh_state`. Then replace the function declarations
with these:

```c
// shell.h
char **sh_split_line(char *line);
int sh_parse_command(char **words, sh_command *cmd);
void sh_free_command(sh_command *cmd);
int sh_apply_redirections(const sh_command *cmd);
sh_builtin_fn sh_find_builtin(const char *name);
int sh_execute(sh_state *sh, sh_command *cmd);
```

## Parsing redirections

`parse_command` walks through the words. Ordinary words go into a new `argv`
array. A redirection word takes the next word as its file name. It's a syntax
error if there is no next word (`ls >`), if the next word is another
redirection (`ls > >`), or if there is no command at all (`> out.txt`).

The new `argv` array holds pointers to the same strings as `words`, so it
needs one `malloc` and no copies. It can't be longer than `words`, so `n + 1`
slots are always enough.

`parse_command` takes the number of words `n` as a parameter, rather than
stopping at `NULL`. That seems unnecessary now, but in the next section we'll
use it to parse one command out of the middle of a pipeline.

```c
// parse.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shell.h"

static int is_redirection(const char *word) {
    return strcmp(word, "<") == 0 || strcmp(word, ">") == 0 ||
           strcmp(word, ">>") == 0;
}

static int syntax_error(const char *near) {
    fprintf(stderr, "mysh: syntax error near '%s'\n",
            near != NULL ? near : "newline");
    return -1;
}

// Parses the n words starting at `words` into `cmd`.
// words[n] must be readable: it is NULL or the word after the command.
static int parse_command(char **words, int n, sh_command *cmd) {
    cmd->in = NULL;
    cmd->out = NULL;
    cmd->append = 0;
    cmd->argv = malloc((n + 1) * sizeof(char *));
    if (cmd->argv == NULL) {
        perror("mysh: malloc");
        return -1;
    }
    int argc = 0;
    for (int i = 0; i < n; i++) {
        if (!is_redirection(words[i])) {
            cmd->argv[argc++] = words[i];
            continue;
        }
        if (i + 1 >= n || is_redirection(words[i + 1])) {
            return syntax_error(words[i + 1]);
        }
        if (strcmp(words[i], "<") == 0) {
            cmd->in = words[i + 1];
        } else {
            cmd->out = words[i + 1];
            cmd->append = strcmp(words[i], ">>") == 0;
        }
        i++;
    }
    cmd->argv[argc] = NULL;
    if (argc == 0) {
        return syntax_error(words[n]);
    }
    return 0;
}

int sh_parse_command(char **words, sh_command *cmd) {
    int n = 0;
    while (words[n] != NULL) {
        n++;
    }
    return parse_command(words, n, cmd);
}

void sh_free_command(sh_command *cmd) {
    free(cmd->argv);
}
```

If a command has two output redirections (`ls > a > b`), the last one wins,
and `a` is never created. Other shells create both files. Keeping a list of
redirections would fix that; we keep the simpler version.

## Applying redirections

```c
// redirect.c
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "shell.h"

static int redirect(const char *path, int flags, int target_fd) {
    int fd = open(path, flags, 0644);
    if (fd < 0) {
        fprintf(stderr, "mysh: %s: %s\n", path, strerror(errno));
        return -1;
    }
    if (dup2(fd, target_fd) < 0) {
        perror("mysh: dup2");
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

int sh_apply_redirections(const sh_command *cmd) {
    if (cmd->in != NULL && redirect(cmd->in, O_RDONLY, STDIN_FILENO) < 0) {
        return -1;
    }
    if (cmd->out != NULL) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        if (redirect(cmd->out, flags, STDOUT_FILENO) < 0) {
            return -1;
        }
    }
    return 0;
}
```

## Running a command with redirections

For a program, the order is: fork, then in the child apply the redirections,
then `execvp`. If a redirection fails (`cat < nosuchfile`), the child exits
with status 1 without running the command.

Builtins are harder, because they run in the shell itself. If we redirected
the shell's fd 1 for `cd /tmp > out.txt` and left it that way, all later
output, including the prompt, would go into the file. So `run_builtin` saves
the shell's fd 0 and 1 with `dup`, which returns a new descriptor to the same
file, applies the redirections, runs the builtin, then puts the saved
descriptors back.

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

// Runs in the child, after fork. Never returns.
static void exec_child(const sh_command *cmd) {
    if (sh_apply_redirections(cmd) < 0) {
        _exit(1);
    }
    execvp(cmd->argv[0], cmd->argv);
    int err = errno;  // save it: fprintf may change errno
    fprintf(stderr, "mysh: %s: %s\n", cmd->argv[0], strerror(err));
    _exit(err == ENOENT ? 127 : 126);
}

// Runs a builtin in the shell itself, with its redirections,
// then puts the shell's own stdin and stdout back.
static int run_builtin(sh_state *sh, sh_command *cmd, sh_builtin_fn builtin) {
    int saved_in = dup(STDIN_FILENO);
    int saved_out = dup(STDOUT_FILENO);
    int status = 1;
    if (sh_apply_redirections(cmd) == 0) {
        status = builtin(sh, cmd->argv);
    }
    fflush(stdout);
    dup2(saved_in, STDIN_FILENO);
    dup2(saved_out, STDOUT_FILENO);
    close(saved_in);
    close(saved_out);
    return status;
}

int sh_execute(sh_state *sh, sh_command *cmd) {
    sh_builtin_fn builtin = sh_find_builtin(cmd->argv[0]);
    if (builtin != NULL) {
        return run_builtin(sh, cmd, builtin);
    }
    pid_t pid = fork();
    if (pid < 0) {
        perror("mysh: fork");
        return 1;
    }
    if (pid == 0) {
        exec_child(cmd);
    }
    int ws;
    if (waitpid(pid, &ws, 0) < 0) {
        perror("mysh: waitpid");
        return 1;
    }
    return status_from_wait(ws);
}
```

The `fflush(stdout)` in `run_builtin` sends anything the builtin printed to
the redirected file before we switch fd 1 back to the terminal. Our builtins
don't print to `stdout` yet, but an `echo` or `pwd` builtin would.

## The main loop

`main` grows, so we move the work for one line into its own function. A
syntax error sets the status to 2, as in other shells. `sh_free_command` is
called in both cases, because `parse_command` may have allocated `argv`
before it found the error.

```c
// main.c
static void run_line(sh_state *sh, char **words) {
    sh_command cmd;
    if (sh_parse_command(words, &cmd) == 0) {
        sh->last_status = sh_execute(sh, &cmd);
    } else {
        sh->last_status = 2;
    }
    sh_free_command(&cmd);
}
```

Put it above `main`, and in the loop replace
`sh.last_status = sh_execute(&sh, words);` with `run_line(&sh, words);`.

## Trying it out

```
mysh> ls -d /tmp > out.txt
mysh> cat out.txt
/tmp
mysh> ls -d /etc >> out.txt
mysh> wc -l < out.txt
2
mysh> ls >
mysh: syntax error near 'newline'
[2] mysh> cat < nosuch
mysh: nosuch: No such file or directory
[1] mysh> ls /nosuchdir > out.txt
ls: cannot access '/nosuchdir': No such file or directory
[2] mysh>
```

In the last command the error still reaches the screen, because `ls` writes
errors to fd 2, which we didn't redirect.

Words must be separated by spaces for now: `ls>out.txt` is one word to our
splitter. The tokenizer in [Quotes and variables](08-quotes-and-variables.md)
fixes that.

Next section: [Pipes](06-pipes.md)
[Table of contents](../README.md#contents)
