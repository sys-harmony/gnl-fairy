<p align="center">
  <img src="assets/banner.svg" alt="gnl-fairy: a stress tester for 42's get_next_line" width="100%">
</p>

<p align="center">
  <a href="https://github.com/sys-harmony/gnl-fairy/actions/workflows/selftest.yml"><img alt="selftest" src="https://img.shields.io/github/actions/workflow/status/sys-harmony/gnl-fairy/selftest.yml?branch=main&style=flat-square&label=selftest&labelColor=0d1117"></a>
  <img alt="42 subject v14.3" src="https://img.shields.io/badge/42_subject-v14.3-a21caf?style=flat-square&labelColor=0d1117">
  <img alt="Linux" src="https://img.shields.io/badge/platform-Linux-a21caf?style=flat-square&labelColor=0d1117&logo=linux&logoColor=white">
  <img alt="Bash 4.4+" src="https://img.shields.io/badge/Bash-4.4%2B-a21caf?style=flat-square&labelColor=0d1117&logo=gnubash&logoColor=white">
  <img alt="C" src="https://img.shields.io/badge/engine-C-a21caf?style=flat-square&labelColor=0d1117&logo=c&logoColor=white">
  <img alt="AddressSanitizer and Valgrind" src="https://img.shields.io/badge/memcheck-ASan_%2B_Valgrind-a21caf?style=flat-square&labelColor=0d1117">
  <img alt="runtime ~5 s" src="https://img.shields.io/badge/runtime-~5_s-a21caf?style=flat-square&labelColor=0d1117">
  <img alt="license MIT" src="https://img.shields.io/badge/license-MIT-a21caf?style=flat-square&labelColor=0d1117">
</p>

<p align="center"><sub>Parallel fork-per-test runner in C and Bash · fault injection through <code>--wrap</code> · one engine shared by four testers</sub></p>

A tester for 42's **get_next_line** (subject v14.3). Every scenario at `BUFFER_SIZE` 1, 42, 9999 and 10000000, under AddressSanitizer, Valgrind, fault injection on `read` and `malloc`, plus every check the subject asks for, in about 5 seconds.

One of four testers, with [libft-fairy](https://github.com/sys-harmony/libft-fairy), [printf-fairy](https://github.com/sys-harmony/printf-fairy) and [codexion-fairy](https://github.com/sys-harmony/codexion-fairy): same display, same verdicts, same engine.

**Under the hood:** a Bash driver checks the subject's rules while the test binaries build in parallel, then runs them on every core. Each test forks into its own process with a timeout, `-Wl,--wrap` makes `malloc` and `read` fail on demand, and AddressSanitizer and Valgrind reports come down to the faulty line of your code. One engine for the four testers, itself tested on every push against a reference project and known bugs.

## 🚀 Usage

Clone it inside your get_next_line repository, then run it:

```bash
git clone https://github.com/sys-harmony/gnl-fairy.git
./gnl-fairy/run.sh          # failing tests only
./gnl-fairy/run.sh -v       # every test, for every BUFFER_SIZE
./gnl-fairy/run.sh -x       # up to the first failure only
./gnl-fairy/run.sh --log    # failing tests here, every test in gnl-fairy/trace.log
```

The exit status is `0` when everything passed (warnings included), `1` otherwise, and `2` when the tester cannot run (a missing tool, an unknown option), so it fits in a script or a CI. Colors show on a terminal only, and never with `NO_COLOR` set: redirected to a file, the output is plain text.

`--log` writes a trace to `gnl-fairy/trace.log`, or elsewhere with `--log=FILE`: what `-v` shows, without colors, under the date, the commits of the tester and of your project, the system, and the versions of `cc`, `valgrind` and `norminette`. One file to keep from a CI run or to show in an evaluation.

`-x` (or `--fail-fast`) stops at the first failure: the test that failed is shown, then the verdict; the steps after it do not run. A run takes seconds instead of minutes while you fix one thing at a time, but only a run without it gives the whole picture.

## 📊 Output

```
╔════════════════════════════════════════════╗
║                GNL-FAIRY 🧚                ║
╚════════════════════════════════════════════╝

🔖 Version ............................. Bonus
📂 Files ................................ Done
📖 README ............................... Done
📝 Norm ................................. Done
📋 Prototype ............................ Done
🧱 Compilation .......................... Done
🔍 External functions ................... Done
🌍 Global variables ..................... Done
🔨 Test build ........................... Done
📋 Bonus prototype ...................... Done
🧱 Bonus compilation .................... Done
🔍 Bonus external functions ............. Done
🌍 Bonus global variables ............... Done
🧮 Bonus single static .................. Done
🔨 Bonus test build ..................... Done
🧪 Tests .............................. Failed

── lines · BUFFER_SIZE=1 ─────────────────────
[KO] one char, no newline
     ↳ line 1: expected "a", got NULL
[KO] three lines, no trailing newline
     ↳ line 3: expected "line3", got NULL

── long lines · BUFFER_SIZE=1 ────────────────
[KO] 5000-char line, no newline
     ↳ line 1: expected "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"… (5000 chars), got NULL
…

🧪 Bonus tests .......................... Done
🧹 Cleanup .............................. Done

╔════════════════════════════════════════════╗
║            OH NO... YOU FAILED!            ║
╚════════════════════════════════════════════╝

✘ Tests · 31/204 tests failed · 4.60s
```

Only what did not pass is listed, each time with its reason: the first line that differs (expected vs got), a crash signal or a timeout. Tests are built with `-g`: what follows points to your file and line.

A failure whose reason repeats an earlier one is not shown again: the first one says in how many more tests it happened and names up to three of them. `-v` and the trace still show every test.

- An AddressSanitizer report comes in three lines: the error, the line of your code where it happens and its caller, and the memory involved: where the block was allocated or freed, or the variable overrun. A test that hits the same error as the one above says so in one line: one bug often fails many tests.
- Valgrind's findings come summed up, once per issue however many runs, `BUFFER_SIZE` and tests hit it: what it is (a leak, an invalid read...), the line of your code where it starts, its callers there, and the runs and tests that showed it. At most five issues show, all of them with `-v`.
- The full reports are kept in `gnl-fairy/sanitizer.log` and `gnl-fairy/valgrind.log`, never printed: `-v` adds the tests that passed, not thousands of lines.

## ⚖️ Failures and warnings

A **failure** is a bug or a clear subject violation. A **warning** is something debatable: worth a look, maybe a question from your evaluator, never a failure; a test that only warns shows `[WARN]`, not `[KO]`. A working get_next_line passes. Under the green or red verdict, a yellow line says so when there are warnings above, a failed run included.

Warnings, for get_next_line:

- after a `read()` error: a partial line returned instead of `NULL`, or the stash kept (the next file on that fd starts with stale data)
- `read()` called with another size than `BUFFER_SIZE`, or the whole file read before the first line comes back
- a `static` variable declared outside any function
- a GB or more of static data at `BUFFER_SIZE` 10000000 (a buffer per fd: `static char buf[OPEN_MAX][BUFFER_SIZE + 1]`): a smaller machine may not even load it
- memory still held at exit after reading to the end (Valgrind's *still reachable*), or leaks left unchecked because Valgrind cannot load over ~1 GB of static data
- a valid but high fd (1023) not served
- anything going wrong with `BUFFER_SIZE` 0 or -1, outside the subject
- a README that does not look like the subject's description, project files git does not track, or deleted but still committed
- outside git, a `.c` with an active `main()` that the build does not use (a local test): left out of the checks, and named; a `main()` in a comment does not count, one left in a built source stays graded
- `norminette` or `valgrind` missing, `valgrind` or AddressSanitizer not working: that check did not run, and the tester says how to install or fix it

## 🧪 What is checked

| Step | What |
|---|---|
| 🔖 Version | Bonus when `get_next_line_bonus.c` exists |
| 📂 Files | the subject's files at the root, and no other `.c` or `.h` among the graded ones (a local, untracked `main.c` is fine; outside git, a `.c` with an active `main()` that is not one of the subject's files is left out); project files not committed, or deleted but still committed (warning) |
| 📖 README | there at the root of the repository (failure), with the italic first line, *Description*, *Instructions*, *Resources* and how AI was used (warnings). Any language goes: a translation is checked for its italics, its "42", its headings and its mention of AI; what a pattern cannot read surely is left to the evaluator |
| 📝 Norm | `norminette` on the graded files |
| 📋 Prototype | the compiler checks the header against `char *get_next_line(int fd)` |
| 🧱 Compilation | `-Wall -Wextra -Werror`, without `-D BUFFER_SIZE` (a default must exist) and with each tested size |
| 🔍 External functions | `read`, `malloc`, `free` only. `memset`, `memcpy` and `__stack_chk_fail` the compiler emits on its own are allowed, unless written in the sources |
| 🌍 Global variables | none, `const` ones included (failure); a `static` outside any function warns, and so does a GB or more of static data at the largest `BUFFER_SIZE` |
| 🧮 Bonus single static | a single `static` variable |
| 🧪 Tests | below, at each `BUFFER_SIZE` |

**Lines:** empty file, one char with and without `\n`, lone `\n`, empty lines, no final `\n`, spaces and tabs, CRLF kept as is. Each file is read to the end against a reference split, then `NULL` is expected twice.

**Long lines:** 5000 and 20000 characters, 1000 short lines, and lines of `BUFFER_SIZE - 1`, `BUFFER_SIZE` and `BUFFER_SIZE + 1` characters: the end of a line falls just before, on and just after the end of a `read()`.

**fds:** -1, closed, `INT_MAX`, a directory and `/dev/null` give `NULL`; fd 1023 works; stdin as a pipe with `read()` delivering 1 to 5 bytes at a time, as pipes and terminals do.

**State and `read()`:** a new file on the same fd number after the end; a `read()` error in the middle of a line, then the file reopened; the size asked to `read()` and how far it reads ahead (warnings).

**Bonus:** three fds read interleaved, in turn to the end, two fds on the same content, a `read()` error on one fd sparing the others.

**Leaks:** Valgrind at `BUFFER_SIZE` 1, 42 and 9999: full reads, an 8 KB line, a `read()` error, and each `malloc` failing in turn until every allocation site has failed once; for the bonus, several fds at once.

## 🔍 How it works

- `BUFFER_SIZE` is a compile-time constant: every test binary is built for each size, all in parallel, then all run in parallel. Every core of the machine is used.
- AddressSanitizer runs with the functional tests up to `BUFFER_SIZE` 9999, Valgrind with the leak tests. ASan, compiled in, is fast enough for every test and catches overflows even without a crash, on the stack too; Valgrind, 20 to 50 times slower, catches leaks and uninitialised values. A binary ASan cannot start (huge static arrays) is rebuilt without it.
- Every test runs in its own process with a timeout: a crash or an infinite loop fails that test only, and the remaining timeouts shrink to 1 second.
- `-Wl,--wrap=malloc,--wrap=read` lets the tests make a `malloc` fail, make `read` fail on one fd or deliver a few bytes at a time, and watch what `read` is asked.
- Expected lines come from the content itself (`gnl_expected_next`): a scenario is one line in a table.
- The test binaries print every test and tag the lines only `-v` shows: one run gives the terminal its view, and the trace of `--log` the full one.

## ✅ Self-test

The tester is tested too. It must pass a reference project without a warning, and catch known bugs, one patch each, with the lines it must report. All are solutions to the subject, so they stay in a private repository. `selftest/selftest.sh` runs the tester on all of them, as cloned in a project; GitHub Actions does it on every push and pull request, on Ubuntu 22.04 with `mawk` as on 42's machines and on the latest Ubuntu with `gawk`, and keeps the traces.

## 📋 Requirements

Linux with `bash` 4.4+, `cc` (AddressSanitizer used when available), `nm`, `valgrind`, `norminette` (`pipx install norminette`), `perl` and coreutils. A missing tool stops the run with the package that provides it; `valgrind` and `norminette` only skip their check.

## 📁 Structure

```
gnl-fairy/
├── .github/workflows/   # the self-test, on every push
├── assets/banner.svg    # this page's banner
├── LICENSE              # MIT
├── run.sh               # the steps; its "fairy core" is shared by the four testers
├── utils.c              # malloc and read wrappers, reference split; the C fairy core
├── gnl_fairy.h          # t_test, RUN_GROUP, the wrappers' controls
├── basic_tests.c        # mandatory scenarios; at BUFFER_SIZE 0 and -1, warnings only
├── basic_tests_bonus.c  # several fds at once
├── leak_tests.c         # under Valgrind
├── leak_tests_bonus.c   # under Valgrind, several fds
└── selftest/            # runs the tester on a reference project and known bugs (private)
```

Adding a test: one line in its group's table, a content (`{"name", .content = "..."}`) or a function.

## 💖 Credits

Created with ✨ by **sys-harmony**. Issues and new edge cases are welcome. Released under the [MIT License](LICENSE).
