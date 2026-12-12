# Lesson 08 — Quotes and variables

> ← [Signals](07-signals.md) · [Course index](../README.md) · [Appendix: other designs, and what to build next](09-appendix.md) →


Our splitter cuts at every space, so `echo "a  b"` gives two words, `"a` and
`b"`, instead of one word with two spaces inside. In this section we replace
it with a real *tokenizer* that understands quotes, expands `$HOME` and `$?`,
and treats `|`, `<`, `>` and `>>` as separate tokens even without spaces
around them, so that `ls>out.txt` works.

```
mysh> echo "a  b" 'c $HOME' "$HOME" $?
a  b c $HOME /home/you 0
```

## The rules

| Text       | Meaning                                                          |
| ---------- | ---------------------------------------------------------------- |
| `'...'`    | everything inside is literal, including `$` and `"`              |
| `"..."`    | spaces and `'` are literal, but `$` is still expanded            |
| `$NAME`    | the value of the environment variable `NAME`, or nothing if unset |
| `$?`       | the status of the last command                                   |
| `$` alone  | a literal `$`                                                    |

The quote characters themselves are removed, and pieces next to each other
join into one word: `"a"b'c'` is the single word `abc`. A word only ends at
a space or an operator that is *outside* quotes.

A variable name is made of letters, digits and `_`, and can't start with a
digit. It stops at the first other character, so in `$HOME/bin` the name is
`HOME`.

## A small state machine

We walk through the line one character at a time, and remember one thing:
which quote we are inside, if any. That gives three states:

```
              '                          "
   ┌────────┐ ──► ┌───────────┐   ┌────────┐ ──► ┌───────────┐
   │ normal │     │ in single │   │ normal │     │ in double │
   └────────┘ ◄── └───────────┘   └────────┘ ◄── └───────────┘
              '                          "
```

| State     | space       | `'`          | `"`          | `$`     |
| --------- | ----------- | ------------ | ------------ | ------- |
| normal    | ends a word | enter single | enter double | expand  |
| in single | literal     | leave        | literal      | literal |
| in double | literal     | literal      | leave        | expand  |

If the line ends while we are still inside quotes (`echo "abc`), that's a
syntax error.

## Words are now built, not cut

Splitting in place worked because each word was a slice of `line`. That's no
longer true: removing quotes and inserting `$HOME`'s value produce text that
isn't in `line`. So each word is now built in its own buffer, which grows as
we append characters to it. When the buffer is full, we double its size with
`realloc`. Doubling means the total copying work stays proportional to the
word's length: appending a character costs O(1) on average.

```c
// tokenize.c
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shell.h"

// A string that grows as we append to it.
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} sh_buf;

static int buf_push(sh_buf *b, char c) {
    if (b->len + 1 >= b->cap) {
        size_t cap = b->cap == 0 ? 16 : b->cap * 2;
        char *data = realloc(b->data, cap);
        if (data == NULL) {
            return -1;
        }
        b->data = data;
        b->cap = cap;
    }
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
    return 0;
}

static int buf_push_str(sh_buf *b, const char *s) {
    for (; *s != '\0'; s++) {
        if (buf_push(b, *s) < 0) {
            return -1;
        }
    }
    return 0;
}
```

The `+ 1` keeps room for the `'\0'`, so `data` is always a valid C string.

We don't know in advance how many words there will be either, so the array of
words grows the same way. It always ends with `NULL`, like before:

```c
// tokenize.c
// A NULL-terminated array of words that grows as we append to it.
typedef struct {
    char **items;
    size_t len;
    size_t cap;
} sh_words;

static int words_push(sh_words *w, char *word) {
    if (w->len + 1 >= w->cap) {
        size_t cap = w->cap == 0 ? 8 : w->cap * 2;
        char **items = realloc(w->items, cap * sizeof(char *));
        if (items == NULL) {
            return -1;
        }
        w->items = items;
        w->cap = cap;
    }
    w->items[w->len++] = word;
    w->items[w->len] = NULL;
    return 0;
}
```

Every word is now its own allocation, so `free(words)` is no longer enough:
we must free each word, then the array.

```c
// tokenize.c
void sh_free_words(char **words) {
    for (int i = 0; words[i] != NULL; i++) {
        free(words[i]);
    }
    free(words);
}
```

## Expanding a variable

`expand` is called when we reach a `$`. It appends the expansion to the
current word and moves the index past the variable name.

```c
// tokenize.c
static int is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\n';
}

static int is_operator_char(char c) {
    return c == '|' || c == '<' || c == '>';
}

// line[*i] is '$'. Appends the expansion to `word` and moves *i past it.
static int expand(const char *line, size_t *i, sh_buf *word, int last_status) {
    size_t j = *i + 1;
    if (line[j] == '?') {
        char number[16];
        snprintf(number, sizeof(number), "%d", last_status);
        *i = j + 1;
        return buf_push_str(word, number);
    }
    if (!isalpha((unsigned char)line[j]) && line[j] != '_') {
        *i = j;
        return buf_push(word, '$');  // a lone '$' stays as it is
    }
    size_t start = j;
    while (isalnum((unsigned char)line[j]) || line[j] == '_') {
        j++;
    }
    char *name = strndup(line + start, j - start);
    if (name == NULL) {
        return -1;
    }
    const char *value = getenv(name);
    free(name);
    *i = j;
    return value != NULL ? buf_push_str(word, value) : 0;
}
```

`getenv` returns a pointer into the environment, which we don't own. We copy
its characters into our buffer, and never store or free that pointer.

The cast to `unsigned char` before `isalpha` matters: passing a negative
`char` (any byte above 127 on most systems) to these functions is undefined
behaviour.

## Reading tokens

An operator is one character, except `>>`:

```c
// tokenize.c
// Reads one operator at line[*i]: "|", "<", ">" or ">>".
static char *read_operator(const char *line, size_t *i) {
    size_t len = (line[*i] == '>' && line[*i + 1] == '>') ? 2 : 1;
    char *op = strndup(line + *i, len);
    *i += len;
    return op;
}
```

`read_word` is the state machine. `quote` holds the current state: `0` for
normal, or the quote character we are inside.

There is one subtle case. `""` is an empty word: `echo "" x` passes two
arguments to `echo`. But an unset variable outside quotes gives no word at
all: `echo $NOPE x` passes only `x`, like in other shells. To tell them apart
we remember whether the word contained quotes. If the buffer is still empty
at the end, the word was `""` (keep an empty string) or nothing at all
(`*word` stays `NULL`, and the caller skips it).

```c
// tokenize.c
// Reads one word at line[*i], removing quotes and expanding variables.
// Sets *word to NULL when the word turned out to be empty and unquoted.
static int read_word(const char *line, size_t *i, int last_status,
                     char **word) {
    sh_buf buf = {NULL, 0, 0};
    char quote = 0;  // 0, '\'' or '"'
    int quoted = 0;
    while (line[*i] != '\0') {
        char c = line[*i];
        if (quote == 0 && (is_blank(c) || is_operator_char(c))) {
            break;
        }
        if (quote == 0 && (c == '\'' || c == '"')) {
            quote = c;
            quoted = 1;
            (*i)++;
        } else if (c == quote) {
            quote = 0;
            (*i)++;
        } else if (c == '$' && quote != '\'') {
            if (expand(line, i, &buf, last_status) < 0) {
                free(buf.data);
                return -1;
            }
        } else {
            if (buf_push(&buf, c) < 0) {
                free(buf.data);
                return -1;
            }
            (*i)++;
        }
    }
    if (quote != 0) {
        fprintf(stderr, "mysh: syntax error: unclosed %c\n", quote);
        free(buf.data);
        return -1;
    }
    if (buf.data == NULL && quoted) {
        buf.data = strdup("");  // "" is an empty word, not no word
        if (buf.data == NULL) {
            return -1;
        }
    }
    *word = buf.data;
    return 0;
}
```

Finally, `sh_tokenize` skips blanks and reads tokens until the end of the
line. It starts with an array of 8 slots that holds only `NULL`, so an empty
line still returns a valid, empty array. On any error, it frees every word it
has built so far, and returns `NULL`.

```c
// tokenize.c
char **sh_tokenize(const char *line, int last_status) {
    sh_words words = {malloc(8 * sizeof(char *)), 0, 8};
    if (words.items == NULL) {
        return NULL;
    }
    words.items[0] = NULL;
    size_t i = 0;
    while (1) {
        while (is_blank(line[i])) {
            i++;
        }
        if (line[i] == '\0') {
            return words.items;
        }
        char *word = NULL;
        if (is_operator_char(line[i])) {
            word = read_operator(line, &i);
            if (word == NULL) {
                break;
            }
        } else if (read_word(line, &i, last_status, &word) < 0) {
            break;
        }
        if (word != NULL && words_push(&words, word) < 0) {
            free(word);
            break;
        }
    }
    sh_free_words(words.items);
    return NULL;
}
```

## Plugging it in

Delete `split.c`. In `shell.h`, replace the declaration of `sh_split_line`
with:

```c
// shell.h
char **sh_tokenize(const char *line, int last_status);
void sh_free_words(char **words);
```

In `main.c`, tokenize instead of splitting, and free with `sh_free_words`. A
syntax error such as an unclosed quote sets the status to 2, and the shell
carries on with the next line. (Running out of memory is reported the same
way, without a message: good enough for us.)

```c
// main.c
        char **words = sh_tokenize(line, sh.last_status);
        if (words == NULL) {
            sh.last_status = 2;
            continue;
        }
        if (words[0] != NULL) {
            run_line(&sh, words);
        }
        sh_free_words(words);
```

Nothing else changes. The parser and the pipeline code still receive an array
of words ending with `NULL`. They don't care that the words are now separate
allocations, because they only point at them, and `sh_free_words` frees them
once, at the end of the line.

## Trying it out

```
mysh> echo "a  b"
a  b
mysh> echo "a"b'c'
abc
mysh> echo '$HOME' "$HOME" $HOME/bin
$HOME /home/you /home/you/bin
mysh> echo $NOPE x
x
mysh> ls nosuchdir
ls: cannot access 'nosuchdir': No such file or directory
[2] mysh> echo $?
2
mysh> echo "abc
mysh: syntax error: unclosed "
[2] mysh> ls>out.txt
mysh> cat out.txt|wc -l
2
mysh> echo $ "it's"
$ it's
```

Run a few of these under `valgrind --leak-check=full ./mysh`, including the
unclosed quote, to check that the error paths free everything.

One limitation is left. Since tokens are plain strings, a quoted `">"` looks
the same as a real `>` to the parser, so `echo ">"` is treated as a
redirection. The [appendix](09-appendix.md) explains how to fix it.

That's the whole shell. The appendix compares other ways we could have built
each part, and suggests features to add next.

Next section: [Appendix](09-appendix.md)
[Table of contents](../README.md#contents)
