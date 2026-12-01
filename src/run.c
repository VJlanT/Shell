#include "shell.h"

static int	builtin_cd(char **words)
{
	char	*target = NULL;

	if (words[1] && words[2])
	{
		fprintf(stderr, "cd: too many arguments\n");
		return (0);
	}
	target = words[1];
	if (!target)
		target = getenv("HOME");
	if (!target)
	{
		fprintf(stderr, "cd: HOME not set\n");
		return (0);
	}
	if (chdir(target) < 0)
		perror("cd");
	return (0);
}

static int	builtin_exit(char **words)
{
	(void)words;
	return (1);
}

static void	run_external(char **words)
{
	pid_t	pid;

	pid = fork();
	if (pid < 0)
	{
		perror("fork");
		return ;
	}
	if (pid == 0)
	{
		if (execvp(words[0], words) < 0)
		{
			perror(words[0]);
			_exit(1);
		}
	}
	else
		waitpid(pid, NULL, 0);
}

int	run_command(char **words)
{
	if (!words || !*words)
		return (0);
	if (strcmp(words[0], "cd") == 0)
		return (builtin_cd(words));
	if (strcmp(words[0], "exit") == 0)
		return (builtin_exit(words));
	run_external(words);
	return (0);
}
