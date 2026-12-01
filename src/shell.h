#ifndef SHELL_H
# define SHELL_H

# include <stdio.h>
# include <sys/types.h>
# include <stdlib.h>
# include <unistd.h>
# include <sys/wait.h>
# include <string.h>

char	**split_line(char *line);
int	run_command(char **words);

#endif
