# Lesson 01 — The read loop

> ← [Introduction](00-setup-and-mental-model.md) · [Course index](../README.md) · [Splitting a line](02-splitting-a-line.md) →


The first job of a shell is to print a prompt, read a line, and do it again
until the user is done. In this section we write that loop. For now, the shell
only prints back what you type.

## Where input comes from

Every process starts with three open *file descriptors*: small numbers that
refer to open files or terminals.

| Number | Name            | In C     | Usually connected to |
| ------ | --------------- | -------- | -------------------- |
| 0      | standard input  | `stdin`  | the keyboard         |
| 1      | standard output | `stdout` | the screen           |
| 2      | standard error  | `stderr` | the screen           |

When you type in a terminal, the characters wait in standard input until you
press Enter. Our shell reads them from `stdin`.

## Reading a line with `getline`

A command line can be any length, so a fixed-size buffer is a bad fit. We use
`getline`, which allocates the buffer for us and grows it as needed:

```c
ssize_t getline(char **lineptr, size_t *n, FILE *stream);
```

We pass the *addresses* of our buffer pointer and of its capacity, because
`getline` needs to change them. If we start with `line = NULL` and `cap = 0`,
`getline` allocates the first buffer itself. On later calls it reuses the
same buffer, and grows it only if a line doesn't fit.

`getline` returns the number of characters read, including the trailing
`'\n'`, or `-1` at the end of input. The end of input happens when the user
presses Ctrl-D on an empty line, or when the input is a file or a pipe that
has no more data.

The buffer is allocated with `malloc`, so we must `free` it. Since `getline`
reuses it, we free it once, after the loop, not once per line. Other ways to
read a line, and why we don't use them, are compared in the
[appendix](09-appendix.md).

## The loop

```c
// main.c
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    char *line = NULL;
    size_t cap = 0;

    while (1) {
        printf("mysh> ");
        fflush(stdout);
        if (getline(&line, &cap, stdin) == -1) {
            break;
        }
        printf("%s", line);
    }
    free(line);
    return 0;
}
```

Why `fflush(stdout)`? When `stdout` is a terminal, the C library keeps output
in a buffer until it sees a newline. Our prompt has no newline, so without
`fflush` it could stay in the buffer while the shell waits for input, and you
would type at an empty screen.

## Trying it out

```
$ make
$ ./mysh
mysh> hello
hello
mysh> ls -l /tmp
ls -l /tmp
mysh>                <- Ctrl-D here
$
```

The shell should also stop on its own when its input runs out:

```
$ printf 'one\ntwo\n' | ./mysh
mysh> one
mysh> two
mysh> $
```

Notice that `getline` gave us `"ls -l /tmp\n"`, with the newline at the end.
We'll need to deal with it in the next section.

Next section: [Splitting a line](02-splitting-a-line.md)
[Table of contents](../README.md#contents)
