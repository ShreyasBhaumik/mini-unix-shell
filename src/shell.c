#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_LINE 4096
#define MAX_TOKENS 512
#define MAX_ARGS 128
#define MAX_COMMANDS 32

typedef enum {
    TOK_WORD, TOK_PIPE, TOK_IN, TOK_OUT, TOK_APPEND
} TokenType;

typedef struct {
    TokenType type;
    char *text;
} Token;

typedef struct {
    char *argv[MAX_ARGS];
    char *input_path;
    char *output_path;
    bool append;
} Command;

static volatile sig_atomic_t child_running = 0;

static void free_tokens(Token *tokens, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        free(tokens[i].text);
    }
}

static void print_error(const char *context) {
    fprintf(stderr, "msh: %s: %s\n", context, strerror(errno));
}

/* Tokenise words, single/double quotes, backslash escapes and shell operators. */
static int tokenize(const char *line, Token *tokens, size_t *count) {
    size_t i = 0, n = 0;
    while (line[i] != '\0') {
        while (isspace((unsigned char)line[i])) ++i;
        if (line[i] == '\0' || line[i] == '\n') break;
        if (n >= MAX_TOKENS) {
            fprintf(stderr, "msh: too many tokens\n");
            return -1;
        }

        if (line[i] == '|') {
            tokens[n++] = (Token){TOK_PIPE, NULL};
            ++i;
            continue;
        }
        if (line[i] == '<') {
            tokens[n++] = (Token){TOK_IN, NULL};
            ++i;
            continue;
        }
        if (line[i] == '>') {
            ++i;
            if (line[i] == '>') {
                tokens[n++] = (Token){TOK_APPEND, NULL};
                ++i;
            } else {
                tokens[n++] = (Token){TOK_OUT, NULL};
            }
            continue;
        }

        char word[MAX_LINE];
        size_t w = 0;
        char quote = '\0';
        while (line[i] != '\0') {
            char c = line[i];
            if (quote == '\0' && (isspace((unsigned char)c) ||
                                  c == '|' || c == '<' || c == '>')) {
                break;
            }
            if (c == '\\' && quote != '\'') {
                ++i;
                if (line[i] == '\0') {
                    fprintf(stderr, "msh: trailing escape character\n");
                    return -1;
                }
                c = line[i++];
            } else if (quote != '\0' && c == quote) {
                quote = '\0';
                ++i;
            } else if (quote == '\0' && (c == '\'' || c == '"')) {
                quote = c;
                ++i;
            } else {
                if (w + 1 >= sizeof(word)) {
                    fprintf(stderr, "msh: token too long\n");
                    return -1;
                }
                word[w++] = c;
                ++i;
            }
        }
        if (quote != '\0') {
            fprintf(stderr, "msh: unmatched quote\n");
            return -1;
        }
        if (w == 0) {
            fprintf(stderr, "msh: empty token\n");
            return -1;
        }
        word[w] = '\0';
        tokens[n].type = TOK_WORD;
        tokens[n].text = strdup(word);
        if (tokens[n].text == NULL) {
            perror("strdup");
            return -1;
        }
        ++n;
    }
    *count = n;
    return 0;
}

static int parse_commands(Token *tokens, size_t count,
                          Command *commands, size_t *command_count) {
    size_t cmd = 0, argc = 0;
    memset(commands, 0, sizeof(Command) * MAX_COMMANDS);

    if (count == 0) {
        *command_count = 0;
        return 0;
    }

    for (size_t i = 0; i < count; ++i) {
        Token *t = &tokens[i];
        if (t->type == TOK_PIPE) {
            if (argc == 0 || cmd + 1 >= MAX_COMMANDS) {
                fprintf(stderr, "msh: invalid or excessive pipeline\n");
                return -1;
            }
            commands[cmd].argv[argc] = NULL;
            ++cmd;
            argc = 0;
            continue;
        }

        if (t->type == TOK_IN || t->type == TOK_OUT || t->type == TOK_APPEND) {
            if (i + 1 >= count || tokens[i + 1].type != TOK_WORD) {
                fprintf(stderr, "msh: redirection requires a filename\n");
                return -1;
            }
            char *filename = tokens[++i].text;
            if (t->type == TOK_IN) {
                if (commands[cmd].input_path != NULL) {
                    fprintf(stderr, "msh: duplicate input redirection\n");
                    return -1;
                }
                commands[cmd].input_path = filename;
            } else {
                if (commands[cmd].output_path != NULL) {
                    fprintf(stderr, "msh: duplicate output redirection\n");
                    return -1;
                }
                commands[cmd].output_path = filename;
                commands[cmd].append = (t->type == TOK_APPEND);
            }
            continue;
        }

        if (argc + 1 >= MAX_ARGS) {
            fprintf(stderr, "msh: too many arguments\n");
            return -1;
        }
        commands[cmd].argv[argc++] = t->text;
    }

    if (argc == 0) {
        fprintf(stderr, "msh: incomplete pipeline or empty command\n");
        return -1;
    }
    commands[cmd].argv[argc] = NULL;
    *command_count = cmd + 1;
    return 0;
}

static int redirect_fd(const char *path, int target, int flags) {
    int fd = open(path, flags, 0644);
    if (fd < 0) {
        print_error(path);
        return -1;
    }
    if (dup2(fd, target) < 0) {
        print_error("dup2");
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

static int run_builtin(Command *cmd, bool in_child) {
    char **argv = cmd->argv;
    if (strcmp(argv[0], "cd") == 0) {
        const char *destination = argv[1];
        if (destination == NULL) destination = getenv("HOME");
        if (destination == NULL) {
            fprintf(stderr, "msh: cd: HOME is not set\n");
            return 1;
        }
        if (chdir(destination) != 0) {
            print_error("cd");
            return 1;
        }
        return 0;
    }
    if (strcmp(argv[0], "pwd") == 0) {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd)) == NULL) {
            print_error("pwd");
            return 1;
        }
        puts(cwd);
        return 0;
    }
    if (strcmp(argv[0], "exit") == 0) {
        if (in_child) return 0;
        exit(EXIT_SUCCESS);
    }
    return -1;
}

static bool is_builtin(const char *name) {
    return strcmp(name, "cd") == 0 || strcmp(name, "pwd") == 0 ||
           strcmp(name, "exit") == 0;
}

static int execute_pipeline(Command *commands, size_t count) {
    if (count == 1 && is_builtin(commands[0].argv[0])) {
        int saved_in = dup(STDIN_FILENO);
        int saved_out = dup(STDOUT_FILENO);
        if (saved_in < 0 || saved_out < 0) {
            print_error("dup");
            if (saved_in >= 0) close(saved_in);
            if (saved_out >= 0) close(saved_out);
            return 1;
        }

        int status = 0;
        if (commands[0].input_path != NULL &&
            redirect_fd(commands[0].input_path, STDIN_FILENO, O_RDONLY) != 0) {
            status = 1;
        }
        if (status == 0 && commands[0].output_path != NULL) {
            int flags = O_WRONLY | O_CREAT |
                        (commands[0].append ? O_APPEND : O_TRUNC);
            if (redirect_fd(commands[0].output_path, STDOUT_FILENO, flags) != 0)
                status = 1;
        }
        if (status == 0) status = run_builtin(&commands[0], false);

        fflush(stdout);
        (void)dup2(saved_in, STDIN_FILENO);
        (void)dup2(saved_out, STDOUT_FILENO);
        close(saved_in);
        close(saved_out);
        return status;
    }

    int pipes[MAX_COMMANDS - 1][2];
    pid_t pids[MAX_COMMANDS];
    size_t created_pipes = 0, started = 0;

    for (size_t i = 0; i + 1 < count; ++i) {
        if (pipe(pipes[i]) < 0) {
            print_error("pipe");
            for (size_t j = 0; j < created_pipes; ++j) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }
            return 1;
        }
        ++created_pipes;
    }

    for (size_t i = 0; i < count; ++i) {
        pid_t pid = fork();
        if (pid < 0) {
            print_error("fork");
            break;
        }
        if (pid == 0) {
            signal(SIGINT, SIG_DFL);

            if (i > 0 && dup2(pipes[i - 1][0], STDIN_FILENO) < 0) {
                print_error("dup2");
                _exit(1);
            }
            if (i + 1 < count && dup2(pipes[i][1], STDOUT_FILENO) < 0) {
                print_error("dup2");
                _exit(1);
            }
            for (size_t j = 0; j < created_pipes; ++j) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            if (commands[i].input_path != NULL &&
                redirect_fd(commands[i].input_path, STDIN_FILENO, O_RDONLY) != 0)
                _exit(1);
            if (commands[i].output_path != NULL) {
                int flags = O_WRONLY | O_CREAT |
                            (commands[i].append ? O_APPEND : O_TRUNC);
                if (redirect_fd(commands[i].output_path, STDOUT_FILENO, flags) != 0)
                    _exit(1);
            }

            if (is_builtin(commands[i].argv[0]))
                _exit(run_builtin(&commands[i], true));

            execvp(commands[i].argv[0], commands[i].argv);
            fprintf(stderr, "msh: %s: %s\n", commands[i].argv[0], strerror(errno));
            _exit(errno == ENOENT ? 127 : 126);
        }
        pids[started++] = pid;
    }

    for (size_t i = 0; i < created_pipes; ++i) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    int last_status = 0;
    for (size_t i = 0; i < started; ++i) {
        int status;
        while (waitpid(pids[i], &status, 0) < 0) {
            if (errno == EINTR) continue;
            print_error("waitpid");
            status = 1 << 8;
            break;
        }
        if (i + 1 == started) {
            if (WIFEXITED(status)) last_status = WEXITSTATUS(status);
            else if (WIFSIGNALED(status)) last_status = 128 + WTERMSIG(status);
            else last_status = 1;
        }
    }
    return last_status;
}

static void handle_sigint(int signal_number) {
    (void)signal_number;
    if (!child_running) {
        const char prompt[] = "\nmsh$ ";
        (void)write(STDOUT_FILENO, prompt, sizeof(prompt) - 1);
    }
}

int main(void) {
    char *line = NULL;
    size_t capacity = 0;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handle_sigint;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);

    while (1) {
        if (isatty(STDIN_FILENO)) {
            printf("msh$ ");
            fflush(stdout);
        }

        ssize_t length = getline(&line, &capacity, stdin);
        if (length < 0) {
            if (feof(stdin)) break;
            if (errno == EINTR) {
                clearerr(stdin);
                continue;
            }
            print_error("getline");
            break;
        }

        Token tokens[MAX_TOKENS] = {{0}};
        size_t token_count = 0;
        if (tokenize(line, tokens, &token_count) != 0) {
            free_tokens(tokens, token_count);
            continue;
        }

        Command commands[MAX_COMMANDS];
        size_t command_count = 0;
        if (parse_commands(tokens, token_count, commands, &command_count) == 0 &&
            command_count > 0) {
            (void)execute_pipeline(commands, command_count);
        }
        free_tokens(tokens, token_count);
    }

    free(line);
    return EXIT_SUCCESS;
}
