# Lesson 02 — Splitting a line

> ← [The read loop](01-the-read-loop.md) · [Course index](../README.md) · [Running a program](03-running-a-program.md) →


To run `ls -l /tmp`, the kernel wants the program name and each argument as
separate strings, in an array that ends with `NULL`. This is the same shape
as the `argv` that `main` receives:

```
 "ls -l /tmp\n"   ──►   words ──► ┌───┐
                                  │ ● ┼──► "ls"
                                  │ ● ┼──► "-l"
                                  │ ● ┼──► "/tmp"
                                  │ ╳ │    NULL: no more words
                                  └───┘
```

The array has no length field. Code that reads it stops at the `NULL`. So
three words need four slots.

## What is a word?

For now, a word is a run of characters that are not separators, and the
separators are space, tab and newline. With that rule:

| Line              | Words              |
| ----------------- | ------------------ |
| `ls -l /tmp\n`    | `ls`, `-l`, `/tmp` |
| `  ls   -l  \n`   | `ls`, `-l`         |
| `ls\t-l\n`        | `ls`, `-l`         |
| `\n` or `   \n`   | none               |

The newline that `getline` leaves at the end is just another separator, so the
last word is `/tmp` and not `/tmp\n`.

This rule can't handle quotes: `echo "a  b"` would give two words. We'll write
a proper tokenizer in [Quotes and variables](08-quotes-and-variables.md).

## Splitting in place

We don't copy the words. Instead, we write `'\0'` over each separator in
`line`, and store pointers to the start of each word. This is what `strtok`
does, but written ourselves, without its hidden state.

```
 before:  l s ␣ - l ␣ / t m p \n \0
 after:   l s \0 - l \0 / t m p \0 \0
          ▲      ▲      ▲
          │      │      └── words[2]
          │      └── words[1]
          └── words[0]
```

This needs a single `malloc`, for the array of pointers. The words themselves
live inside `line`, so we must never `free` a word: we free only the array.
The words stop being valid when `getline` reuses `line` for the next line, but
by then we have finished with them.

We go through the line twice: once to count the words, so we know how big the
array must be, and once to fill it.

First, the header that our files will share:

```c
// shell.h
#ifndef SHELL_H
#define SHELL_H

char **sh_split_line(char *line);

#endif
```

Then the splitter. `in_word` remembers whether the previous character was part
of a word. A word starts each time we go from "not in a word" to "in a word".

```c
// split.c
#include <stdlib.h>

#include "shell.h"

static int is_separator(char c) {
    return c == ' ' || c == '\t' || c == '\n';
}

static int count_words(const char *s) {
    int count = 0;
    int in_word = 0;
    for (int i = 0; s[i] != '\0'; i++) {
        if (is_separator(s[i])) {
            in_word = 0;
        } else if (!in_word) {
            in_word = 1;
            count++;
        }
    }
    return count;
}

char **sh_split_line(char *line) {
    char **words = malloc((count_words(line) + 1) * sizeof(char *));
    if (words == NULL) {
        return NULL;
    }
    int n = 0;
    int in_word = 0;
    for (int i = 0; line[i] != '\0'; i++) {
        if (is_separator(line[i])) {
            line[i] = '\0';
            in_word = 0;
        } else if (!in_word) {
            words[n++] = &line[i];
            in_word = 1;
        }
    }
    words[n] = NULL;
    return words;
}
```

The `+ 1` in the `malloc` is the slot for `NULL`. Forgetting it is the classic
bug here. An empty line gives `count_words(line) == 0`, so we allocate one
slot and return `[NULL]`.

## Using it

In `main.c`, we split each line and print the words between brackets, so
that stray spaces or newlines are easy to see:

```c
// main.c
#include <stdio.h>
#include <stdlib.h>

#include "shell.h"

int main(void) {
    char *line = NULL;
    size_t cap = 0;

    while (1) {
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
        for (int i = 0; words[i] != NULL; i++) {
            printf("[%s]\n", words[i]);
        }
        free(words);
    }
    free(line);
    return 0;
}
```

## Trying it out

```
mysh> ls -l /tmp
[ls]
[-l]
[/tmp]
mysh>    ls    -l
[ls]
[-l]
mysh>
mysh>
```

An empty or blank line prints nothing. If you have `valgrind`, run
`valgrind --leak-check=full ./mysh`, type a few lines, press Ctrl-D, and check
that all heap blocks were freed.

Next section: [Running a program](03-running-a-program.md)
[Table of contents](../README.md#contents)
