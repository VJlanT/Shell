# Lesson 06 — Pipes

> ← [Redirections](05-redirections.md) · [Course index](../README.md) · [Signals](07-signals.md) →


```
mysh> ls -l /tmp | wc -l
```

A pipe connects the output of one program to the input of the next. `ls`
writes into the pipe, `wc` reads from it, and both run at the same time.

## `pipe`

```c
int pipe(int fds[2]);
```

`pipe` creates a channel inside the kernel and gives us two file descriptors:
`fds[1]` is the end we write into, `fds[0]` the end we read from. (0 is for
input like stdin, 1 is for output like stdout.)

```
   ┌────┐  fds[1]  ┌──────────────┐  fds[0]  ┌────┐
   │ ls │─────────►│ kernel buffer│─────────►│ wc │
   └────┘          └──────────────┘          └────┘
```

The buffer has a limited size, often 64 KiB. If it's full, the writer waits
until the reader takes some data. If it's empty, the reader waits until data
arrives.

## End of input means every write end is closed

How does `wc` know that `ls` has finished? Its `read` returns 0 (end of
input) once **every** descriptor for the write end of the pipe is closed, in
every process.

That's the trap. `fork` copies the descriptor table, so a pipe created before
forking has its ends open in the shell and in each child. If any copy of the
write end stays open anywhere, even in the shell, which never writes to it,
`wc` waits forever, and the shell waits forever for `wc`.

So the rule is: every process closes every pipe descriptor it doesn't use.

## The recipe

For `ls | wc -l`:

```
 shell
   │ pipe(fds)
   │ fork ──────────► child 1 (ls)
   │                    dup2(fds[1], 1)
   │                    close(fds[0]); close(fds[1])
   │                    execvp("ls", ...)
   │ close(fds[1])
   │ fork ──────────► child 2 (wc)
   │                    dup2(fds[0], 0)
   │                    close(fds[0])
   │                    execvp("wc", ...)
   │ close(fds[0])
   │ wait for both children
```

For a longer pipeline, `a | b | c`, we need one pipe between each pair of
commands. We create them one at a time in a loop. Before forking command `i`,
we create the pipe to the next command, unless `i` is the last. We keep
`prev_read`, the read end of the previous pipe, which becomes the input of
command `i`. This way the shell never holds more than three pipe descriptors
at once, however long the pipeline. The other way to do it is described in
the [appendix](09-appendix.md).

We start all the commands before waiting for any of them. If the shell waited
for `ls` before starting `wc`, and `ls` filled the pipe buffer, `ls` would
wait for a reader that doesn't exist yet: a deadlock.

## Representing a pipeline

A pipeline is a list of commands:

```c
// shell.h
typedef struct {
    sh_command *cmds;
    int count;
} sh_pipeline;
```

Add it after `sh_command`. `sh_parse_command`, `sh_free_command` and
`sh_execute` become `sh_parse_pipeline`, `sh_free_pipeline` and
`sh_run_pipeline`, so the function declarations are now:

```c
// shell.h
char **sh_split_line(char *line);
int sh_parse_pipeline(char **words, sh_pipeline *pl);
void sh_free_pipeline(sh_pipeline *pl);
int sh_apply_redirections(const sh_command *cmd);
sh_builtin_fn sh_find_builtin(const char *name);
int sh_run_pipeline(sh_state *sh, sh_pipeline *pl);
```

## Parsing a pipeline

We count the `|` words to know how many commands there are, then cut `words`
at each `|` and pass each piece to `parse_command` from the previous section.
This is where its `n` parameter is useful: the piece ends at the `|`, not at
`NULL`. `words[n]` is then the `|`, so an empty command reports
`syntax error near '|'` for `| ls` and `ls | | wc`, and `near 'newline'` for
`ls |`.

Replace `sh_parse_command` and `sh_free_command` in `parse.c` with:

```c
// parse.c
int sh_parse_pipeline(char **words, sh_pipeline *pl) {
    int n = 0;
    int count = 1;
    for (; words[n] != NULL; n++) {
        if (strcmp(words[n], "|") == 0) {
            count++;
        }
    }
    pl->count = 0;
    pl->cmds = calloc(count, sizeof(sh_command));
    if (pl->cmds == NULL) {
        perror("mysh: malloc");
        return -1;
    }
    int start = 0;
    for (int i = 0; i <= n; i++) {
        if (i < n && strcmp(words[i], "|") != 0) {
            continue;
        }
        sh_command *cmd = &pl->cmds[pl->count++];
        if (parse_command(words + start, i - start, cmd) < 0) {
            return -1;
        }
        start = i + 1;
    }
    return 0;
}

void sh_free_pipeline(sh_pipeline *pl) {
    for (int i = 0; i < pl->count; i++) {
        free(pl->cmds[i].argv);
    }
    free(pl->cmds);
}
```

We increase `pl->count` *before* parsing each command, so that if parsing
fails, `sh_free_pipeline` still frees the `argv` it allocated. `calloc` fills
the array with zeros, so `argv` is `NULL` in a command that was never
reached, and `free(NULL)` does nothing.

## Builtins in a pipeline

Each command of a pipeline runs in its own child, so it can be connected to
the pipes. That includes builtins: in `cd /tmp | cat`, the `cd` runs in a
child and changes the child's directory, not the shell's. Bash behaves the
same way. Only a builtin that is alone on its line runs in the shell itself.

So `exec_child` must also handle builtins: it runs the builtin and exits with
its status. It now needs the shell state for that. Replace it in `run.c`:

```c
// run.c
// Runs in the child, after fork. Never returns.
static void exec_child(sh_state *sh, const sh_command *cmd) {
    if (sh_apply_redirections(cmd) < 0) {
        _exit(1);
    }
    sh_builtin_fn builtin = sh_find_builtin(cmd->argv[0]);
    if (builtin != NULL) {
        int status = builtin(sh, cmd->argv);
        fflush(stdout);
        _exit(status);
    }
    execvp(cmd->argv[0], cmd->argv);
    int err = errno;  // save it: fprintf may change errno
    fprintf(stderr, "mysh: %s: %s\n", cmd->argv[0], strerror(err));
    _exit(err == ENOENT ? 127 : 126);
}
```

Each child connects its pipes first and applies its own redirections after,
so in `echo hi | cat > out.txt`, the file wins over the pipe for `cat`'s
output.

## Waiting and the status

The status of a pipeline is the status of its last command, so
`ls /nosuch | wc -l` succeeds because `wc` succeeds. We wait for every child,
so none are left as zombies, and keep the status of the last one. `wait`
waits for any child; when there are none left, it returns -1.

```c
// run.c
// Waits for every child. Returns the status of `last_pid`.
static int wait_children(pid_t last_pid) {
    int status = 1;
    int ws;
    pid_t pid;
    while ((pid = wait(&ws)) > 0) {
        if (pid == last_pid) {
            status = status_from_wait(ws);
        }
    }
    return status;
}
```

## Running the pipeline

Replace `sh_execute` with `sh_run_pipeline`:

```c
// run.c
int sh_run_pipeline(sh_state *sh, sh_pipeline *pl) {
    if (pl->count == 1) {
        sh_builtin_fn builtin = sh_find_builtin(pl->cmds[0].argv[0]);
        if (builtin != NULL) {
            return run_builtin(sh, &pl->cmds[0], builtin);
        }
    }

    int prev_read = -1;  // read end of the previous pipe, or -1
    pid_t last_pid = -1;
    for (int i = 0; i < pl->count; i++) {
        int is_last = (i == pl->count - 1);
        int fds[2] = {-1, -1};
        if (!is_last && pipe(fds) < 0) {
            perror("mysh: pipe");
            break;
        }
        pid_t pid = fork();
        if (pid < 0) {
            perror("mysh: fork");
            if (!is_last) {
                close(fds[0]);
                close(fds[1]);
            }
            break;
        }
        if (pid == 0) {
            if (prev_read != -1) {
                dup2(prev_read, STDIN_FILENO);
                close(prev_read);
            }
            if (!is_last) {
                dup2(fds[1], STDOUT_FILENO);
                close(fds[0]);
                close(fds[1]);
            }
            exec_child(sh, &pl->cmds[i]);
        }
        if (prev_read != -1) {
            close(prev_read);
        }
        prev_read = fds[0];
        if (!is_last) {
            close(fds[1]);
        }
        last_pid = pid;
    }
    if (prev_read != -1) {
        close(prev_read);
    }
    return wait_children(last_pid);
}
```

Follow the descriptors in the parent. After forking command `i`, the parent
closes the previous read end (child `i` has its own copy now) and the new
write end (only child `i` writes to it). It keeps only the new read end, for
command `i + 1`. For the last command `fds[0]` is `-1`, so `prev_read` goes
back to `-1`. If `pipe` or `fork` fails, we stop starting commands, close what
is still open, and wait for the children we already started.

Finally, `run_line` in `main.c` uses the pipeline:

```c
// main.c
static void run_line(sh_state *sh, char **words) {
    sh_pipeline pl;
    if (sh_parse_pipeline(words, &pl) == 0) {
        sh->last_status = sh_run_pipeline(sh, &pl);
    } else {
        sh->last_status = 2;
    }
    sh_free_pipeline(&pl);
}
```

## Trying it out

```
mysh> ls -d /tmp /etc | wc -l
2
mysh> cat /etc/passwd | grep root | wc -l
2
mysh> yes | head -n 3
y
y
y
mysh> ls /nosuchdir | wc -l
ls: cannot access '/nosuchdir': No such file or directory
0
mysh> cd /tmp | cat
mysh> ls |
mysh: syntax error near 'newline'
[2] mysh>
```

`yes` prints `y` forever, but the pipeline still ends: when `head` exits,
the read end is closed, and the kernel kills `yes` with `SIGPIPE` on its next
write.

`sleep 1 | sleep 1` should take one second, not two, which shows that both
commands run at the same time. If a pipeline hangs, a write end is still open
somewhere: run `ls -l /proc/<pid>/fd` for the shell's PID in another terminal
and look for leftover `pipe:` entries.

Next section: [Signals](07-signals.md)
[Table of contents](../README.md#contents)
