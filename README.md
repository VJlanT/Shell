# Write a shell in C

A [shell](https://en.wikipedia.org/wiki/Unix_shell) is the program you talk to
in a terminal. You type `ls -l /tmp`, and it finds the program, starts it,
waits for it, and asks for the next command. Behind that simple loop are some
of the most important ideas in Unix: processes, system calls, file
descriptors and signals.

In this tutorial, we write a small shell in C, step by step. It runs
programs, has the `cd` and `exit` builtins, supports redirections (`<`, `>`,
`>>`) and pipelines (`a | b | c`), survives Ctrl-C, and understands quotes and
variables (`"$HOME"`, `'$HOME'`, `$?`). By working through it, you will gain:

- An understanding of what really happens when you run a command
- Hands-on experience with `fork`, `execvp`, `waitpid`, `pipe`, `dup2` and
  `sigaction`
- Practice with C memory management: who allocates, who frees, and when

C is a good language for this because:

- The system calls a shell uses are C functions, so nothing stands between
  you and the operating system
- It's the language real shells such as `bash` and `dash` are written in

This tutorial assumes you know the basics of C: functions, pointers, arrays,
`malloc` and `free`. You don't need to know anything about processes or
system calls: each idea is explained before it's used. You need Linux,
macOS, or WSL on Windows.

The full implementation is around 600 lines of code. Each section ends with a
shell you can compile and try. Expect a few hours to work through it all.

## Contents

0. [Introduction](lessons/00-setup-and-mental-model.md)
1. [The read loop](lessons/01-the-read-loop.md)
2. [Splitting a line](lessons/02-splitting-a-line.md)
3. [Running a program](lessons/03-running-a-program.md)
4. [Builtins and exit status](lessons/04-builtins.md)
5. [Redirections](lessons/05-redirections.md)
6. [Pipes](lessons/06-pipes.md)
7. [Signals](lessons/07-signals.md)
8. [Quotes and variables](lessons/08-quotes-and-variables.md)
9. [Appendix: other designs, and what to build next](lessons/09-appendix.md)

Lessons 0 to 6 give you a working shell. Lessons 7 and 8 make it pleasant
to use.

## Credits

This tutorial was written by VJlanT. Its structure is inspired by James
Routley's [Write a hash table in C](https://github.com/jamesroutley/write-a-hash-table).
