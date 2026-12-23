# Mini Unix Shell (`msh`)

A small Unix-like command interpreter written in C. It is an educational systems-programming project demonstrating process creation, program execution, pipes, file descriptors, redirection, and built-in commands.

## Features

- Execute external programs using `fork()` and `execvp()`.
- Built-ins: `cd`, `pwd`, and `exit`.
- Pipelines with `|` (for example, `cat file.txt | grep hello`).
- Input redirection with `<`.
- Output redirection with `>` and append redirection with `>>`.
- Basic single-quoted and double-quoted arguments.
- Backslash escaping.
- Helpful errors for malformed commands and failed program execution.
- Automated integration tests.

## Requirements

- Linux, macOS, or another POSIX-compatible operating system.
- A C compiler such as GCC or Clang.
- GNU Make.
- Python 3 for the test suite.

Windows users can build and run this project through WSL (Ubuntu is a convenient option).

## Build

```bash
git clone https://github.com/ShreyasBhaumik/mini-unix-shell.git
cd mini-unix-shell
make
```

This creates the `msh` executable in the project root.

## Run

```bash
./msh
```

Example session:

```text
msh$ pwd
/home/user/mini-unix-shell
msh$ echo "Hello from my shell"
Hello from my shell
msh$ printf "pear\napple\n" | sort
apple
pear
msh$ echo "saved text" > output.txt
msh$ cat < output.txt
saved text
msh$ exit
```

You can also provide commands through standard input:

```bash
printf 'pwd\necho hello\nexit\n' | ./msh
```

## Built-in commands

| Command | Description |
|---|---|
| `cd [directory]` | Change the shell's working directory; defaults to `$HOME`. |
| `pwd` | Print the current working directory. |
| `exit` | Exit the shell. |

Built-ins run in the shell process when entered as a standalone command, so `cd` changes the current shell directory. In a pipeline, a built-in runs in a child process, as expected for this simplified implementation.

## Project structure

```text
mini-unix-shell/
├── src/
│   └── shell.c
├── tests/
│   └── test_shell.py
├── .github/
│   └── workflows/
│       └── ci.yml
├── Makefile
├── README.md
├── LICENSE
└── .gitignore
```

## Run tests

```bash
make test
```

The tests exercise external commands, a pipeline, the `pwd` built-in, and input/output redirection.

## Design overview

1. **Read:** `getline()` reads one command line.
2. **Tokenise:** the tokenizer recognises words, quotes, escapes, pipes, and redirection operators.
3. **Parse:** tokens are grouped into commands and their redirections.
4. **Execute:** standalone built-ins execute in the parent process. External commands and pipeline stages run in child processes.
5. **Wait:** the parent waits for all children and returns the final pipeline stage's exit status internally.

## Current limitations

This is deliberately a small teaching shell, not a complete POSIX shell. It does not implement variable expansion, command substitution, globbing, job control, background execution (`&`), here-documents, shell scripting, or full POSIX quoting and expansion rules. It also does not implement terminal process-group management. Avoid treating it as a secure sandbox: commands execute with the permissions of the user running the shell.

## Possible extensions

- Environment-variable expansion (`$HOME`, `$PATH`).
- Background jobs and job control.
- Signal forwarding and terminal process groups.
- Command history.
- Tab completion.
- `&&`, `||`, and `;` operators.
- More complete POSIX shell parsing.

## License

MIT. See [LICENSE](LICENSE).
