# Lesson 00 — Introduction

> [Course index](../README.md) · [The read loop](01-the-read-loop.md) →


A shell is the program that reads what you type in a terminal and runs it.
It looks like magic, but at its core a shell is a short loop:

1. Print a prompt.
2. Read a line.
3. Split the line into words.
4. Run the program named by the first word, and wait for it to finish.
5. Go back to step 1.

Everything else a shell does (`cd`, `>`, `|`, Ctrl-C, quotes, `$HOME`) is
built on top of this loop. In this tutorial we build that loop, then add those
features one by one.

## Three words to know

A **program** is a file on disk that contains instructions. `ls` is a program:
it lives at `/bin/ls` or `/usr/bin/ls`. A program that is not running does
nothing.

A **process** is a running instance of a program. It has a number (its PID),
its own memory, its own current directory and its own open files. The same
program can run many times at once, giving many processes.

A **system call** is a request from a process to the kernel, the core of the
operating system. A C program cannot create a process, open a file or change
directory by itself: it has to ask the kernel. `fork`, `execvp`, `waitpid`,
`chdir`, `open`, `dup2` and `pipe` are the system calls we will use. Their
manual pages are in section 2: `man 2 fork`.

## What happens when you type `ls -l /tmp`

```
 you type:  ls -l /tmp
                │
                ▼
        ┌───────────────┐
        │     shell     │  1. reads the line
        │  (a process)  │  2. splits it into words
        └───────┬───────┘  3. creates a new process
                │          4. turns that process into `ls`
                │          5. waits for it
                ▼
        ┌───────────────┐
        │  ls (process) │  prints the directory listing
        └───────┬───────┘
                │ finishes with an exit status
                ▼
        the shell prints the prompt again
```

Why does the shell create a new process instead of running `ls` itself? The
only way to start a program is to *replace* the current process with it. If
the shell replaced itself with `ls`, the shell would be gone when `ls`
finished. So it first makes a copy of itself, and only the copy becomes `ls`.
We'll see exactly how in [Running a program](03-running-a-program.md).

## What we'll build

By the end of the tutorial, our shell, `mysh`, will support:

```
mysh> ls -l /tmp                         # running programs
mysh> cd /tmp                            # builtins: cd, exit
mysh> ls > out.txt                       # redirections: <, >, >>
mysh> cat /etc/passwd | grep root | wc -l   # pipelines
mysh> sleep 10                           # Ctrl-C stops sleep, not the shell
mysh> echo "$HOME" '$HOME' $?            # quotes and variables
```

The full implementation is around 600 lines of C, spread over a few small
files. Each section adds one feature and ends with a shell you can compile and
try.

## Setting up

You need a Unix-like system: Linux, macOS, or WSL on Windows. The shell relies
on `fork`, which does not exist on native Windows. On Windows, run
`wsl --install` in an administrator terminal, restart, and do everything inside
WSL.

You also need a C compiler. On Ubuntu or WSL:

```
sudo apt update
sudo apt install build-essential
gcc --version
```

Create an empty directory for your shell. All the files in this tutorial go
there. To build them, save this as `Makefile` (the indented line must start
with a tab, not spaces):

```make
CC = gcc
CFLAGS = -Wall -Wextra -Werror -g

mysh: $(wildcard *.c) $(wildcard *.h)
	$(CC) $(CFLAGS) -o mysh $(wildcard *.c)

clean:
	rm -f mysh
```

`-Wall -Wextra` turn on most warnings, and `-Werror` turns them into errors, so
you can't ignore them. `-g` adds debug information for `gdb` and `valgrind`.
Running `make` compiles every `.c` file in the directory into `./mysh`.

To see the ideas above for yourself, try these in your usual terminal:

```
echo $$      # the PID of the shell you are typing in
ps           # the processes running in this terminal
which ls     # where the ls program lives
```

Next section: [The read loop](01-the-read-loop.md)
[Table of contents](../README.md#contents)
