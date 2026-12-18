#include "gnl_fairy.h"

int		g_malloc_wrap_enabled = 0;
int		g_malloc_count;
int		g_malloc_fail_at;
int		g_read_fail_fd = -1;
int		g_read_short = 0;
size_t	g_read_total = 0;
size_t	g_read_bad_size = 0;

/* With -Wl,--wrap=malloc, the n-th malloc (g_malloc_fail_at) returns NULL. */
void	*__wrap_malloc(size_t size) {
	if (g_malloc_wrap_enabled && ++g_malloc_count == g_malloc_fail_at)
		return NULL;
	return __real_malloc(size);
}

/*
 * With -Wl,--wrap=read: fails on g_read_fail_fd; with g_read_short, delivers
 * 1 to 5 bytes at a time like a pipe or a terminal; records the bytes read
 * and any size asked other than BUFFER_SIZE (0, a common fd probe, aside).
 */
ssize_t	__wrap_read(int fd, void *buf, size_t count) {
	static size_t	calls;
	ssize_t			ret;

	if (count != (size_t)BUFFER_SIZE && count != 0)
		g_read_bad_size = count;
	if (fd == g_read_fail_fd)
		return -1;
	if (g_read_short && count > 1 + calls % 5)
		count = 1 + calls % 5;
	calls++;
	ret = __real_read(fd, buf, count);
	if (ret > 0)
		g_read_total += ret;
	return ret;
}

/* ************************************************************************** */
/*                          files and expected lines                          */
/* ************************************************************************** */

/*
 * Returns a read-only fd on a fresh temp file holding content. The file is
 * unlinked at once: it lives as long as the fd, nothing is left in /tmp even
 * when a test crashes or hangs.
 */
int	gnl_tmp_open(const char *content) {
	char	path[] = "/tmp/gnl_fairy_XXXXXX";
	size_t	len = strlen(content);
	int		fd = mkstemp(path);

	if (fd < 0 || write(fd, content, len) != (ssize_t)len)
		die("gnl-fairy: temp file");
	close(fd);
	fd = open(path, O_RDONLY);
	if (fd < 0)
		die("gnl-fairy: temp file");
	unlink(path);
	return fd;
}

char	*make_repeat(char c, size_t n, int trailing_nl) {
	char	*s = malloc(n + 2);

	if (!s)
		die("gnl-fairy: malloc");
	memset(s, c, n);
	s[n] = '\n';
	s[n + !!trailing_nl] = '\0';
	return s;
}

/*
 * The reference: the next line of *cursor as a malloc'd string, with its
 * '\n' unless it ends the content without one. NULL at the end.
 */
char	*gnl_expected_next(const char **cursor) {
	const char	*nl = strchr(*cursor, '\n');
	size_t		n = nl ? (size_t)(nl + 1 - *cursor) : strlen(*cursor);
	char		*line;

	if (!n)
		return NULL;
	line = strndup(*cursor, n);
	if (!line)
		die("gnl-fairy: malloc");
	*cursor += n;
	return line;
}

/* Quotes s into out (96 bytes), '\n' escaped, cut after 32 characters. */
const char	*gnl_show(const char *s, char *out) {
	size_t	i;
	size_t	o = 0;

	if (!s)
		return "NULL";
	out[o++] = '"';
	for (i = 0; s[i] && i < 32; i++) {
		if (s[i] == '\n')
			out[o++] = '\\';
		out[o++] = s[i] == '\n' ? 'n' : s[i];
	}
	out[o++] = '"';
	out[o] = '\0';
	if (s[i])
		snprintf(out + o, 96 - o, "… (%zu chars)", strlen(s));
	return out;
}

/*
 * Reads fd to the end with get_next_line, comparing each line with the
 * reference split of content, then expects NULL twice: a finished fd stays
 * finished. Fails on the first difference.
 */
void	gnl_check_fd(int fd, const char *content) {
	char	*expected;
	char	*got;
	char	b1[96];
	char	b2[96];

	for (int n = 1, nulls = 0; nulls < 2; n++) {
		expected = gnl_expected_next(&content);
		nulls += !expected;
		got = get_next_line(fd);
		if (expected ? !got || strcmp(got, expected) : got != NULL)
			fail("line %d: expected %s, got %s", n, gnl_show(expected, b1), gnl_show(got, b2));
		free(got);
		free(expected);
	}
}

void	gnl_check_content(const char *content) {
	int	fd = gnl_tmp_open(content);

	gnl_check_fd(fd, content);
	close(fd);
}

/*
 * Reads and frees lines until NULL, so that a correct get_next_line frees its
 * stash. Capped: one that never returns NULL (a failure the functional tests
 * report) must not keep Valgrind spinning.
 */
void	gnl_drain(int fd) {
	char	*line;

	for (int n = 0; n < 1000 && (line = get_next_line(fd)) != NULL; n++)
		free(line);
}

static void	run_test(const t_test *t) {
	if (t->fn)
		t->fn();
	else
		gnl_check_content(t->content);
}

/* ═══════════════════════════════ fairy core ═══════════════════════════════ */
/* Identical in the four fairy testers (libft, printf, gnl, codexion): every  */
/* test runs in a child process, so a crash or an infinite loop only fails    */
/* that test. What the child writes (fail and warning lines, sanitizer        */
/* reports, glibc's own "double free" messages) is shown under the test when  */
/* it did not pass.                                                           */

/* Every test is printed: run.sh shows a line tagged VERBOSE_ONLY with -v only
 * (and in the trace of --log), one tagged DEFAULT_ONLY without -v only. */
#define VERBOSE_ONLY	"\001"
#define DEFAULT_ONLY	"\002"

static int	g_count[3];	/* tests passed, failed, passed with warnings */
static int	g_warned;	/* in the child: warning() was called */
static int	g_timeout = TEST_TIMEOUT;	/* 1 second once a test hung */
int			g_lenient = 0;	/* outside the subject: a failure only warns */
static const char	*g_tag = "";	/* starts each line printed */

void	die(const char *what) {
	perror(what);
	exit(EXIT_FAILURE);
}

static void	vreport(const char *tag, const char *fmt, va_list ap) {
	fprintf(stderr, "%s ", tag);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
}

/* Fails the running test: reason shown under it. */
void	fail(const char *fmt, ...) {
	va_list	ap;

	va_start(ap, fmt);
	vreport("↳", fmt, ap);
	va_end(ap);
	_exit(1);
}

/* Flags something debatable: the test still passes, the reason is shown. */
void	warning(const char *fmt, ...) {
	va_list	ap;

	va_start(ap, fmt);
	vreport("⚠", fmt, ap);
	va_end(ap);
	g_warned = 1;
}

/*
 * Runs one test in a child: 0 passed, 1 failed, 2 warned. Its output in log.
 * The child may not write files past OUTPUT_LIMIT: an endless output stops
 * there instead of filling the disk.
 */
static int	fork_test(const t_test *t, char *log, size_t size) {
	static int	fd = -1;
	pid_t		pid;
	int			status;
	ssize_t		n;
	size_t		len;

	if (fd < 0) {
		FILE	*f = tmpfile();

		if (!f)
			die("fairy: tmpfile");
		fd = fileno(f);
	}
	if (ftruncate(fd, 0) < 0 || lseek(fd, 0, SEEK_SET) < 0)
		die("fairy: tmpfile");
	fflush(NULL);
	pid = fork();
	if (pid < 0)
		die("fairy: fork");
	if (!pid) {
		setrlimit(RLIMIT_FSIZE, &(struct rlimit){OUTPUT_LIMIT, OUTPUT_LIMIT});
		dup2(fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		alarm(g_timeout);
		run_test(t);
		_exit(g_warned ? 2 : 0);
	}
	if (waitpid(pid, &status, 0) < 0)
		die("fairy: waitpid");
	n = pread(fd, log, size - 1, 0);
	len = n > 0 ? (size_t)n : 0;
	log[len] = '\0';
	if (WIFEXITED(status))
		return WEXITSTATUS(status) == 2 ? 2 : WEXITSTATUS(status) != 0;
	if (WTERMSIG(status) == SIGXFSZ)
		snprintf(log + len, size - len, "↳ wrote more than %d MB: endless output?\n", OUTPUT_LIMIT >> 20);
	else if (WTERMSIG(status) != SIGALRM)
		snprintf(log + len, size - len, "↳ crashed: %s\n", strsignal(WTERMSIG(status)));
	else {
		snprintf(log + len, size - len, "↳ timeout after %ds (infinite loop?)%s\n", g_timeout,
			g_timeout == TEST_TIMEOUT ? "" : ", cut short since a test hung");
		g_timeout = 1;
	}
	return 1;
}

void	section(const char *title) {
	int	n = WIDTH - 4;

	for (const char *c = title; *c; c++)	/* columns, not bytes: "·" takes two */
		n -= (*c & 0xC0) != 0x80;
	printf("%s\n%s" DIM "──" RESET " " BOLD "%s" RESET " " DIM, g_tag, g_tag, title);
	for (int i = 0; i < (n > 3 ? n : 3); i++)
		fputs("─", stdout);
	puts(RESET);
}

/* A sanitizer report, as print_log sums it up: what, where it starts in the
 * project's code, and where the memory involved was allocated or freed. */
typedef struct s_asan {
	char	kind[128];		/* heap-buffer-overflow, SEGV... */
	char	access[64];		/* WRITE of size 1 */
	char	at[2][512];		/* the faulting frame in the project, its caller there */
	char	region[256];	/* 0 bytes to the right of 1-byte region */
	char	origin[16];		/* allocated, freed */
	char	from[512];		/* the first project frame of that second stack */
	char	hint[128];
	char	file[256];		/* on the stack: the file of the variable's frame */
	int		stack;			/* 1 in the faulting stack, 2 in the second, 3 past it */
	int		frame;			/* on the stack: 1 before the variable's frame, 2 after */
}	t_asan;

/* under: path is in dir */
static int	under(const char *path, const char *dir) {
	size_t	n = dir ? strlen(dir) : 0;

	return n && !strncmp(path, dir, n) && path[n] == '/';
}

/* project_frame: a sanitizer stack line ("#0 0x4cf155 in fn /path/f.c:27:12")
 * as "fn (f.c:27)" when it is the project's code: a source under the current
 * directory (the project) or in a copy of it under FAIRY_TMP, outside the
 * tester. 0 otherwise. */
static int	project_frame(const char *line, char *out, size_t size) {
	static char	cwd[4096];
	const char	*tmp = getenv("FAIRY_TMP");
	char		fn[256];
	char		path[4096];
	const char	*l;
	char		*rel;
	char		*p;

	/* the path may hold spaces: it runs to the end of the line */
	if (!(l = strstr(line, " in ")) || sscanf(l + 4, "%255s", fn) != 1)
		return 0;
	l += 4 + strlen(fn);
	if (*l != ' ' || l[1] != '/')
		return 0;
	snprintf(path, sizeof(path), "%s", l + 1);
	if ((!*cwd && !getcwd(cwd, sizeof(cwd))) || under(path, getenv("FAIRY_TESTER_DIR")))
		return 0;
	if (under(path, cwd))
		rel = path + strlen(cwd) + 1;
	else if (under(path, tmp) && (rel = strchr(path + strlen(tmp) + 1, '/')))
		rel++;		/* past the copy's own directory */
	else
		return 0;
	p = strrchr(rel, '/');
	if ((p = strchr(p ? p : rel, ':')) && (p = strchr(p + 1, ':')))
		*p = '\0';		/* the column */
	snprintf(out, size, "%s (%s)", fn, rel);
	return 1;
}

/* On the stack, the variable the access missed, from its line in the report
 * ("[32, 43) 'buf' (line 16) <== Memory access at offset 43 overflows this
 * variable"): "overflows 'buf' (ft_itoa.c:16)". */
static void	asan_variable(t_asan *a, const char *l, const char *p) {
	const char	*name = strchr(l, '\'');
	const char	*end = name ? strchr(name + 1, '\'') : NULL;
	const char	*verb = p + strspn(p, "0123456789 ");
	int			line = 0;

	if (!end || end > p)
		return ;
	if (!strncmp(verb, "is ", 3))
		verb += 3;
	sscanf(end + 1, " (line %d)", &line);
	snprintf(a->region, sizeof(a->region), "%.*s '%.*s'", (int)(strstr(verb, " this") ? strstr(verb, " this") - verb : 0),
		verb, (int)(end - name - 1), name + 1);
	if (line && a->file[0])
		snprintf(a->region + strlen(a->region), sizeof(a->region) - strlen(a->region), " (%s:%d)", a->file, line);
}

/* Reads one line of a sanitizer report into a. */
static void	asan_line(t_asan *a, const char *l) {
	char		frame[512];
	const char	*p;
	const char	*q;

	if ((p = strstr(l, "AddressSanitizer: ")) && !a->kind[0]) {
		p += 18;
		snprintf(a->kind, sizeof(a->kind), "%.*s", (int)strcspn(p, " (:"), p);
		if (!strncmp(p, "attempting ", 11))
			snprintf(a->kind, sizeof(a->kind), "%.*s", (int)strcspn(p + 11, " (:") + 11, p);
	} else if (!strncmp(l, "READ of size", 12) || !strncmp(l, "WRITE of size", 13))
		snprintf(a->access, sizeof(a->access), "%.*s", (int)(strstr(l, " at ") ? strstr(l, " at ") - l : (long)strlen(l)), l);
	else if (!strncmp(l, "The signal is caused by a ", 26))
		snprintf(a->access, sizeof(a->access), "%.*s", (int)strcspn(l + 26, " "), l + 26);
	else if (!strncmp(l, "Hint: ", 6))
		snprintf(a->hint, sizeof(a->hint), "%s", l + 6);
	else if ((p = strstr(l, " is located ")) && !a->region[0]) {
		p += 12;
		if (!strncmp(p, "in stack of ", 12)) {	/* the frame and its variables follow */
			a->frame = 1;
			a->stack = 3;
			snprintf(a->region, sizeof(a->region), "on the stack");
		} else if ((q = strstr(p, " defined in '"))) {	/* "... 'g' defined in 'f.c:3:13' (0x...)" */
			char	where[256];
			char	*col;

			snprintf(where, sizeof(where), "%.*s", (int)strcspn(q + 13, "'"), q + 13);
			if ((col = strrchr(where, ':')) && col != strchr(where, ':'))
				*col = '\0';
			snprintf(a->region, sizeof(a->region), "%.*s (%s)", (int)(q - p), p, where);
		} else {	/* without the addresses: " [0x..., 0x...)" */
			q = strstr(p, " [");
			snprintf(a->region, sizeof(a->region), "%.*s", (int)(q ? q - p : (long)strlen(p)), p);
		}
	} else if (a->frame == 1 && l[strspn(l, " ")] == '#') {
		a->frame = 2;
		if (project_frame(l, frame, sizeof(frame)) && (p = strchr(frame, '(')) && (q = strrchr(p, ':')))
			snprintf(a->file, sizeof(a->file), "%.*s", (int)(q - p - 1), p + 1);
	} else if (a->frame && (p = strstr(l, "<== Memory access at offset ")))
		asan_variable(a, l, p + 28);
	else if (strstr(l, "allocated by thread") || strstr(l, "freed by thread")) {
		if (a->stack < 2 && !strstr(l, "previously"))
			snprintf(a->origin, sizeof(a->origin), "%s", strstr(l, "freed by") ? "freed" : "allocated");
		a->stack = a->stack < 2 && a->origin[0] ? 2 : 3;
	} else if (l[strspn(l, " ")] == '#') {
		if (!a->stack)
			a->stack = 1;
		if (!project_frame(l, frame, sizeof(frame)))
			return ;
		if (a->stack == 1 && !a->at[0][0])
			strcpy(a->at[0], frame);
		else if (a->stack == 1 && !a->at[1][0] && strncmp(frame, a->at[0], strcspn(a->at[0], " ") + 1))
			strcpy(a->at[1], frame);
		else if (a->stack == 2 && !a->from[0])
			strcpy(a->from, frame);
	}
}

/* Prints the summary of a sanitizer report, or one line if it is the error
 * printed just before: same kind, same faulting line, same allocation (a bug
 * often fails many tests the same way, on blocks of other sizes). */
static void	asan_print(const t_asan *a) {
	static char	last[2048];
	char		key[2048];
	char		s[2048];
	int			n;

	snprintf(key, sizeof(key), "%s|%s|%s|%s|%s", a->kind, a->access, a->at[0], a->origin, a->from);
	if (!strcmp(key, last)) {
		printf("%s     ↳ AddressSanitizer: the same error as above\n", g_tag);
		return ;
	}
	strcpy(last, key);
	n = snprintf(s, sizeof(s), "↳ AddressSanitizer: %s%s%s\n", a->kind, a->access[0] ? ", " : "", a->access);
	if (a->at[0][0])
		n += snprintf(s + n, sizeof(s) - n, "  at %s%s%s\n", a->at[0], a->at[1][0] ? ", called from " : "", a->at[1]);
	else
		n += snprintf(s + n, sizeof(s) - n, "  outside the project's code\n");
	if (a->region[0] || a->from[0])
		n += snprintf(s + n, sizeof(s) - n, "  %s%s%s%s%s\n", a->region, a->region[0] && a->from[0] ? " " : "",
			a->from[0] ? a->origin : "", a->from[0] ? " at " : "", a->from);
	if (a->hint[0])
		snprintf(s + n, sizeof(s) - n, "  %s\n", a->hint);
	for (char *l = s, *e; *l; l = e + 1) {
		e = strchr(l, '\n');
		printf("%s     %.*s\n", g_tag, (int)(e - l), l);
	}
	if (getenv("FAIRY_SANITIZER_LOG"))
		printf("%s       " DIM "full reports: %s" RESET "\n", g_tag, getenv("FAIRY_SANITIZER_LOG"));
}

/* Appends a test's whole output to FAIRY_SANITIZER_LOG in a single write: the
 * test binaries run in parallel, and append to the same file. */
static void	save_report(const char *title, const char *name, const char *log) {
	static char	buf[16384 + 1024];
	const char	*path = getenv("FAIRY_SANITIZER_LOG");
	FILE		*f;
	int			n;

	if (!path || !(f = fopen(path, "a")))
		return ;
	n = snprintf(buf, sizeof(buf), "═══ %s · %s\n\n%s\n", title, name, log);
	if (n > (int)sizeof(buf) - 1)
		n = sizeof(buf) - 1;
	setvbuf(f, NULL, _IONBF, 0);
	fwrite(buf, 1, n, f);
	fclose(f);
}

/* Prints a test's output indented, without the "==pid==" prefixes and the
 * "=====" rulers; a sanitizer report summed up (asan_print), -v included: the
 * whole report goes to FAIRY_SANITIZER_LOG. */
static void	print_log(const char *title, const char *name, const char *log) {
	t_asan		a;
	int			in_asan = 0;
	char		line[1024];
	const char	*end;
	const char	*p;

	if (strstr(log, "ERROR: AddressSanitizer: "))
		save_report(title, name, log);
	for (; *log; log = *end ? end + 1 : end) {
		end = strchr(log, '\n');
		if (!end)
			end = log + strlen(log);
		p = log + strspn(log, "=");
		if (p == end)
			continue ;
		if (p - log == 2 && isdigit(*p) && *(p += strspn(p, "0123456789")) == '=' && p[1] == '=')
			log = p + 2 + (p[2] == ' ');
		if (!in_asan && !strncmp(log, "ERROR: AddressSanitizer: ", 25)) {
			memset(&a, 0, sizeof(a));
			in_asan = 1;
		}
		if (in_asan) {
			snprintf(line, sizeof(line), "%.*s", (int)(end - log), log);
			if (!strncmp(line, "SUMMARY: ", 9)) {
				asan_print(&a);
				return ;
			}
			asan_line(&a, line);
			continue ;
		}
		if (!strncmp(log, "Shadow bytes around", 19))
			return ;
		printf("%s     %.*s\n", g_tag, (int)(end - log), log);
	}
	if (in_asan)		/* cut short: no SUMMARY line */
		asan_print(&a);
}

/* Runs a group of tests and prints them all: a test that passed is for -v
 * only. The title goes once in each view, above the first test it shows. */
void	run_group(const char *title, const t_test *tests, size_t n) {
	static const char	*tags[] = {GREEN "[OK]", RED "[KO]", YELLOW "[OK]", YELLOW "[KO]"};
	static char			log[16384];
	int					titled = 0;	/* 1 in the -v view, 2 in both */
	int					res;

	for (size_t i = 0; i < n; i++) {
		res = fork_test(&tests[i], log, sizeof(log));
		if (res == 1 && g_lenient)
			res = 3;
		g_count[res == 3 ? 2 : res]++;
		if (!titled || (titled == 1 && res)) {
			g_tag = !res ? VERBOSE_ONLY : titled ? DEFAULT_ONLY : "";
			section(title);
			titled = res ? 2 : 1;
		}
		g_tag = res ? "" : VERBOSE_ONLY;
		printf("%s%s" RESET " %s\n", g_tag, tags[res], tests[i].name);
		print_log(title, tests[i].name, log);
		if (res == 1 && getenv("FAIRY_FAIL_FAST"))
			exit(fairy_summary());	/* -x: the first failure ends the run */
	}
	g_tag = "";
}

/* Hands the counts to run.sh; returns the binary's exit status: 0, 1 or 2. */
int	fairy_summary(void) {
	const char	*path = getenv("FAIRY_STATS");
	FILE		*f = path ? fopen(path, "a") : NULL;

	if (f) {
		fprintf(f, "%d %d %d\n", g_count[0] + g_count[2], g_count[1], g_count[2]);
		fclose(f);
	}
	return g_count[1] ? 1 : g_count[2] ? 2 : 0;
}

/* ══════════════════════════════ end of core ═══════════════════════════════ */
