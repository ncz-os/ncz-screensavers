"""Execute production shutdown with a dispatch that dies on calls after loss.

No vendor driver is needed. The simulated exit runs vendor teardown BEFORE
application atexit, reproducing the NVIDIA handler registration order.

The bake stub runs until the cancel flag is set: free_blackhole must store
cancel before pthread_join, otherwise dismissal blocks for the whole bake
(the join here would never return).

Robustness: the harness State struct and the wl_* stub macros are derived
from the production sources at test time, so this test keeps passing when
State gains fields or app_fini touches new Wayland objects.
"""

from pathlib import Path
import re
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]

#: C words that spell a type, never the name a parameter binds.
_TYPE_WORDS = frozenset(
    (
        "void char short int long float double signed unsigned bool _Bool "
        "const volatile static extern inline restrict struct union enum "
        "size_t ssize_t ptrdiff_t intptr_t uintptr_t va_list int8_t int16_t "
        "int32_t int64_t uint8_t uint16_t uint32_t uint64_t"
    ).split()
)


#: The scanner states `_mask` moves through while walking the source.
_MASK_NORMAL = 0
_MASK_STRING = 1
_MASK_CHAR = 2
_MASK_LINE_COMMENT = 3
_MASK_BLOCK_COMMENT = 4


def _mask(text):
    """Return `text` with comments and literals blanked out.

    The scan is a small state machine. Each state consumes exactly one
    character per step, so the masked copy stays the same length as the
    input and an index into the copy is also an index into the original.
    Braces, commas and parentheses inside a message or a comment therefore
    never disturb a structural scan, and a brace in a string cannot close
    a block by accident.

    An unterminated literal or comment runs to the end of the text, which
    is what a C compiler reports for such a source, and the length is
    checked on the way out so the index alignment the scanners rely on
    cannot break silently.
    """
    out = list(text)
    n = len(text)
    i = 0
    state = _MASK_NORMAL
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == _MASK_NORMAL:
            if c == "/" and nxt == "*":
                state = _MASK_BLOCK_COMMENT
                out[i] = " "
                out[i + 1] = " "
                i += 2
                continue
            if c == "/" and nxt == "/":
                state = _MASK_LINE_COMMENT
                out[i] = " "
                out[i + 1] = " "
                i += 2
                continue
            if c == '"':
                state = _MASK_STRING
                out[i] = " "
                i += 1
                continue
            if c == "'":
                state = _MASK_CHAR
                out[i] = " "
                i += 1
                continue
            i += 1
            continue
        if state == _MASK_STRING or state == _MASK_CHAR:
            quote = '"' if state == _MASK_STRING else "'"
            if c == "\\":
                # The backslash escapes whatever follows, so both
                # characters belong to the literal. A backslash at the
                # very end escapes nothing that is there, and the literal
                # simply runs to the end of the text.
                out[i] = " "
                if i + 1 < n:
                    out[i + 1] = " "
                    i += 2
                else:
                    i += 1
                continue
            if c == quote:
                out[i] = " "
                state = _MASK_NORMAL
                i += 1
                continue
            out[i] = " "
            i += 1
            continue
        if state == _MASK_LINE_COMMENT:
            if c == "\n":
                # A line comment ends at the newline; the newline itself
                # stays so the comment does not swallow the next line.
                state = _MASK_NORMAL
                i += 1
                continue
            out[i] = " "
            i += 1
            continue
        # _MASK_BLOCK_COMMENT
        if c == "*" and nxt == "/":
            out[i] = " "
            out[i + 1] = " "
            state = _MASK_NORMAL
            i += 2
            continue
        out[i] = " "
        i += 1
    masked = "".join(out)
    # The scanners index the masked copy and the original with the same
    # offsets, so the two must stay exactly as long as each other. This is
    # a plain check rather than an assert so it also holds when Python runs
    # with the assertions disabled.
    if len(masked) != len(text):
        raise ValueError("masked copy must keep the input length")
    return masked


def _split_parameters(params):
    """Split a C parameter list at its top-level commas.

    A comma inside a nested parenthesis, bracket or brace belongs to the
    parameter itself (a function-pointer or array parameter), not to the
    parameter list, so `void (*cb)(int, int)` stays one parameter.
    """
    masked = _mask(params)
    parts = []
    depth = 0
    start = 0
    for i, c in enumerate(masked):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "," and depth == 0:
            parts.append(params[start:i])
            start = i + 1
    parts.append(params[start:])
    return parts


def _declared_names(part):
    """Return the identifiers a parameter declaration could bind.

    Only the declarator's own name counts. The base type (`ModeInfo`,
    `unsigned long`) and a struct tag (`struct app`) spell the type, not
    the binding; an array bound (`values[BHI_MAX]`) is a size; and an
    identifier inside a function pointer's parameter list
    (`void (*cb)(size_t n)`) belongs to that inner function.

    A function-pointer declarator hides its name in the group that opens
    with `*` -- `(*cb)` -- so that group is the one that binds, while the
    group that follows it holds the inner function's parameters.
    """
    masked = _mask(part)
    # Each group keeps the tokens at its own nesting level, so a nested
    # identifier is never mistaken for an outer one.
    groups = []
    stack = [[]]
    for match in re.finditer(r"[A-Za-z_]\w*|\*|[()\[\]{}]", masked):
        token = match.group(0)
        if token in "([{":
            stack.append([])
        elif token in ")]}":
            if len(stack) > 1:
                groups.append(stack.pop())
        else:
            stack[-1].append(token)
    groups.extend(stack[1:])
    top = stack[0]
    # The declarator group is the one whose own level holds a '*'.
    for group in groups:
        if "*" in group:
            bound = [tok for tok in group if tok not in _TYPE_WORDS and tok != "*"]
            if bound:
                return bound
    # Otherwise the binding is the last identifier outside any group, so an
    # array bound or a macro never wins over the declared name. A name that
    # directly follows a struct/union/enum keyword is a tag, not a binding.
    for i in range(len(top) - 1, -1, -1):
        token = top[i]
        if token in _TYPE_WORDS:
            continue
        if i and top[i - 1] in ("struct", "union", "enum"):
            return []
        return [token]
    return []


def function(src, name, arg="a"):
    """Extract `static void name(...) {...}` handling nested braces.

    Braces inside string/char literals and comments are ignored so the
    depth count cannot be thrown off by formatting or messages. The
    parameter list is split at top-level commas only, so a
    function-pointer parameter cannot be mistaken for two parameters.

    The argument name is the identifier the body actually dereferences
    (`arg->field`), so a renamed, reordered or oddly spelled parameter
    still resolves. It falls back to the last declared parameter name
    when the body never dereferences one.
    """
    masked = _mask(src)
    needle = "static void " + name + "("
    start = src.index(needle)
    # Skip forward declarations; the body belongs to the definition.
    while re.match(r"[^(){};]*\)\s*;", masked[start + len(needle) :]):
        start = src.index(needle, start + 1)
    open_paren = src.index("(", start)
    depth = 0
    close_paren = -1
    for i in range(open_paren, len(masked)):
        if masked[i] == "(":
            depth += 1
        elif masked[i] == ")":
            depth -= 1
            if depth == 0:
                close_paren = i
                break
    if close_paren < 0:
        raise ValueError(f"no closing parenthesis for `{name}`")
    params = src[open_paren + 1 : close_paren]
    # The body starts at the first brace after the parameter list. Only
    # whitespace and comments may sit between the signature and the body,
    # so a later function's brace is never mistaken for this one's. Every
    # index stays inside the text, so a missing brace is reported instead
    # of letting the scan run past the end and return the rest of the
    # file as if it were the body.
    brace = -1
    for i in range(close_paren + 1, len(masked)):
        if masked[i] == "{":
            brace = i
            break
        if masked[i] not in " \t\r\n":
            raise ValueError(f"no opening brace for the body of `{name}`")
    if brace < 0:
        raise ValueError(f"no opening brace for the body of `{name}`")
    depth = 1
    end = brace + 1
    while end < len(masked):
        if masked[end] == "{":
            depth += 1
        elif masked[end] == "}":
            depth -= 1
            if depth == 0:
                break
        end += 1
    if depth != 0:
        raise ValueError(f"unterminated body for `{name}`")
    body = src[start : end + 1]
    # The parameter the field scan needs is the one the body dereferences.
    # When several are dereferenced the last declared one wins, matching
    # the signature order the field scan expects; a body that
    # dereferences nothing falls back to the last declared name.
    dereferenced = set(re.findall(r"\b([A-Za-z_]\w*)\s*->", masked[start : end + 1]))
    names = []
    for part in _split_parameters(params):
        bound = _declared_names(part)
        if bound:
            names.append(bound[-1])
    if names:
        chosen = [n for n in names if n in dereferenced]
        arg = chosen[-1] if chosen else names[-1]
    return body, arg


#: The State's closing brace, its tag and the terminating semicolon.
_STATE_TAIL_RE = re.compile(r"\}\s*State\s*;")


def production_state_typedef(scene):
    """Extract the production `typedef struct {...} State;` verbatim.

    The closing brace is matched back to its opener, so a struct that
    declares another struct as a member does not end the search early,
    and the tag may be separated from the semicolon by whitespace or a
    comment.
    """
    masked = _mask(scene)
    for match in _STATE_TAIL_RE.finditer(masked):
        depth = 0
        i = match.start()
        while i >= 0:
            if masked[i] == "}":
                depth += 1
            elif masked[i] == "{":
                depth -= 1
                if depth == 0:
                    break
            i -= 1
        if i < 0:
            continue
        head = re.search(r"typedef\s+struct\s*$", masked[:i])
        if not head:
            continue
        return scene[head.start() : match.end()]
    raise ValueError("no `typedef struct {...} State;` in the scene source")


def test_production_state_typedef_large_body():
    """A State body larger than the old 200-char window still finds its typedef."""
    src = (
        "typedef struct {\n"
        "    int a;\n"
        "    int b;\n"
        "    int c;\n"
        "    int d;\n"
        "    int e;\n"
        "    int f;\n"
        "    int g;\n"
        "    int h;\n"
        "    int i;\n"
        "    int j;\n"
        "    int k;\n"
        "    int l;\n"
        "    int m;\n"
        "    int n;\n"
        "    int o;\n"
        "    int p;\n"
        "    int q;\n"
        "    int r;\n"
        "    int s;\n"
        "    int t;\n"
        "    int u;\n"
        "    int v;\n"
        "    int w;\n"
        "    int x;\n"
        "    int y;\n"
        "    int z;\n"
        "} State;\n"
    )
    out = production_state_typedef(src)
    assert out.strip() == src.strip()


def test_function_parser_keeps_nested_parameter_lists_whole():
    """A function-pointer parameter is one parameter, not two."""
    src = (
        "static void app_fini(struct app *a, void (*cb)(int, int)) {\n"
        "    if (a->frame_cb) { cb(1, 2); }\n"
        "}\n"
        "static void later(void) { }\n"
    )
    body, arg = function(src, "app_fini")
    assert arg == "a"
    assert "a->frame_cb" in body
    assert "later" not in body


def test_function_parser_reports_a_missing_body_brace():
    """A function without a body is reported, not silently mis-parsed."""
    with pytest.raises(ValueError, match="no opening brace"):
        function("static void ghost(int x)\n", "ghost")


def test_function_parser_reports_an_unterminated_body():
    """A body that is never closed is reported."""
    with pytest.raises(ValueError, match="unterminated body"):
        function("static void ghost(int x) { if (a) {\n", "ghost")


def test_function_parser_reports_a_missing_closing_parenthesis():
    """An unterminated parameter list is reported."""
    with pytest.raises(ValueError, match="no closing parenthesis"):
        function("static void ghost(int x\n", "ghost")


def test_function_parser_never_reads_past_the_end_of_the_source():
    """A missing brace must not make the body run to the end of the file."""
    src = "static void ghost(int x)\nstatic void other(void) { }\n"
    with pytest.raises(ValueError):
        function(src, "ghost")


def test_mask_keeps_its_length_for_every_literal_shape():
    """The masked copy must stay index-aligned with the original."""
    cases = [
        "",
        '""',
        '"abc"',
        "'a'",
        "'\\''",
        '"a\\"b"',
        '"\\\\"',
        '"trailing\\',
        "'\\'",
        '"unterminated',
        "/* comment */",
        "// line\n",
        "'\\'' /* c */ \"str\"",
    ]
    for text in cases:
        masked = _mask(text)
        assert len(masked) == len(text), text


def test_mask_keeps_its_length_for_random_input():
    """The length invariant holds for arbitrary text, not just literals."""
    alphabet = list("{}()[];,*&\"'\\/*abz_ \n\t#0123")
    state = 1234
    for _ in range(2000):
        state = (state * 1103515245 + 12345) & 0x7FFFFFFF
        length = state % 40
        text = "".join(alphabet[(state >> (i % 12)) % len(alphabet)] for i in range(length))
        masked = _mask(text)
        assert len(masked) == len(text), text
        # Masking only ever replaces a character with a space, so the
        # structural characters of the copy are a subset of the original.
        for i, ch in enumerate(masked):
            if ch != " ":
                assert ch == text[i], (text, masked)


def test_mask_terminates_on_a_trailing_backslash():
    """An escape at the very end must not run past the text."""
    for text in ('"abc\\', "'\\", '"\\\\', "x = 'a\\"):
        masked = _mask(text)
        assert len(masked) == len(text), text
    # The literal and its escape are masked out; the code before it is kept.
    masked = _mask("x = 'a\\")
    assert masked == "x =    "


def test_mask_hides_braces_inside_literals():
    """A brace in a literal cannot close a block."""
    masked = _mask('int a = "}"; /* } */ char c = \'}\';')
    assert "}" not in masked
    assert "{" not in masked


def test_mask_handles_an_unclosed_double_quote():
    """An unterminated literal runs to the end of the text."""
    masked = _mask('char *s = "abc')
    assert masked == "char *s =     "
    assert len(masked) == len('char *s = "abc')


def test_mask_handles_an_unclosed_single_quote():
    """An unterminated character literal runs to the end of the text."""
    masked = _mask("char c = 'a")
    assert masked == "char c =   "
    assert len(masked) == len("char c = 'a")


def test_mask_handles_an_escaped_quote_at_the_end_of_a_line():
    """The escaped quote does not close the literal."""
    masked = _mask('x = "a\\"')
    assert masked == "x =     "
    assert len(masked) == len('x = "a\\"')


def test_mask_handles_an_escaped_backslash_before_a_quote():
    """An escaped backslash leaves the quote to close the literal."""
    masked = _mask('x = "a\\\\"')
    assert masked == "x =      "
    assert len(masked) == len('x = "a\\\\"')


def test_mask_handles_mixed_comments_and_strings():
    """A quote inside a comment does not open a literal."""
    assert _mask('/* " */ int a;') == "        int a;"
    # A line comment runs to the end of the line, so it hides the rest.
    assert _mask('// " */ int a;') == " " * 14
    # A comment opener inside a string is just text.
    assert _mask('x = "/* not a comment */"') == "x =                      "


def test_mask_keeps_the_newline_of_a_line_comment():
    """A line comment ends at the newline, which is left in place."""
    masked = _mask("int a;\n// comment\nint b;\n")
    assert masked == "int a;\n          \nint b;\n"


def test_mask_leaves_a_division_alone():
    """A slash that does not open a comment is ordinary text."""
    assert _mask("a = b / c;") == "a = b / c;"
    assert _mask("a = b / *p;") == "a = b / *p;"


def test_function_parser_binds_the_declarator_not_the_inner_parameters():
    """A function pointer's own name is the binding, not its parameters."""
    src = "static void hook(void (*cb)(size_t n)) { cb(n); }\n"
    _, arg = function(src, "hook")
    assert arg == "cb"
    src = "static void hook(void (*cb)(struct app *a, int n)) { cb(a, n); }\n"
    _, arg = function(src, "hook")
    assert arg == "cb"


def test_function_parser_ignores_an_array_bound():
    """An array bound is a size, not the declared name."""
    src = "static void fill(int values[BHI_MAX]) { values[0] = 1; }\n"
    _, arg = function(src, "fill")
    assert arg == "values"


def test_function_parser_does_not_bind_a_struct_tag():
    """A struct tag names the type, not the parameter."""
    src = "static void hook(struct app) { (void)0; }\n"
    _, arg = function(src, "hook")
    assert arg == "a"


def test_function_parser_reads_the_dereferenced_parameter():
    """The reported argument is the one the body dereferences."""
    src = (
        "static void release(ModeInfo *m, struct app *a) {\n"
        "    m->data = NULL;\n"
        "    a->mi.data = NULL;\n"
        "}\n"
    )
    body, arg = function(src, "release")
    assert arg == "a"
    assert body.count("{") == body.count("}")
    # A single dereferenced parameter resolves to that parameter.
    src = (
        "static void release(ModeInfo *m, int unused) {\n"
        "    m->data = NULL;\n"
        "}\n"
    )
    _, arg = function(src, "release")
    assert arg == "m"


def test_function_parser_falls_back_to_the_declared_name():
    """A parameter the body never dereferences is still reported."""
    src = "static void hook(void (*cb)(int, int)) { cb(1, 2); }\n"
    _, arg = function(src, "hook")
    assert arg == "cb"
    src = "static void fill(int values[4]) { values[0] = 1; }\n"
    _, arg = function(src, "fill")
    assert arg == "values"


def test_function_parser_tolerates_trailing_comments():
    """A comment after the last parameter must not hide its name."""
    src = (
        "static void app_fini(struct app *a /* the app */) {\n"
        "    a->frame_cb = NULL;\n"
        "}\n"
    )
    _, arg = function(src, "app_fini")
    assert arg == "a"


def test_function_parser_ignores_braces_in_literals_and_comments():
    """A brace in a message or a comment must not close the block."""
    src = (
        "static void emit(void) {\n"
        '    const char *msg = "} not the end {";\n'
        "    /* } also not the end */\n"
        "    if (msg) { puts(msg); }\n"
        "}\n"
        "static void later(void) { }\n"
    )
    body, _ = function(src, "emit")
    assert body.endswith("}")
    assert "puts(msg)" in body
    assert "later" not in body


def test_production_state_typedef_skips_earlier_structs():
    """The State typedef is found even when another struct precedes it."""
    scene = (
        "typedef struct {\n int ready;\n} BhPost;\n"
        "typedef struct {\n int b;\n} State;\n"
    )
    state = production_state_typedef(scene)
    assert state.startswith("typedef struct {")
    assert "int b;" in state
    assert "BhPost" not in state


def test_production_state_typedef_matches_the_opening_brace():
    """A member that is itself a struct does not end the search early."""
    scene = (
        "typedef struct {\n"
        " struct { atomic_int running,cancel; } kerr;\n"
        " int y;\n"
        "} State;\n"
    )
    state = production_state_typedef(scene)
    assert state.startswith("typedef struct {")
    assert state.rstrip().endswith(";")
    assert "int y;" in state


def test_production_state_typedef_tolerates_spacing_and_comments():
    """The tag and the semicolon may be separated by whitespace or a note."""
    scene = "typedef struct {\n int b;\n} State /* the state */ ;\n"
    state = production_state_typedef(scene)
    assert state.startswith("typedef struct {")
    assert state.rstrip().endswith(";")
    assert "int b;" in state


def test_shutdown_dispatch(tmp_path):
    harness = (ROOT / "src/gles3_harness.c").read_text()
    scene = (ROOT / "src/gles3_blackhole.c").read_text()
    fini, fini_arg = function(harness, "app_fini")
    release, _ = function(scene, "free_blackhole")
    state_def = production_state_typedef(scene)
    # Drive the actual success branch; a plain exit invokes vendor loss first.
    completion = re.search(r"if\(\+\+g_cap.i>=g_cap.n\)\{([^}]+)\}", scene)[1]
    fields = sorted(
        set(re.findall(r"\b" + re.escape(fini_arg) + r"\s*->\s*(\w+)", fini))
        - {"mi", "configured"}
    )
    wl = sorted(set(re.findall(r"\b(wl_\w+|wp_\w+|zwlr_\w+|xdg_\w+)\(", fini)))
    pre = """#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <pthread.h>
#include <time.h>
#define BHSP_TRIAL_N 30
#include "@KERR_AUTO@"
typedef unsigned GLuint;
typedef int GLint;
typedef unsigned GLenum;
typedef struct {void *data;} ModeInfo;
/* Production type dependencies of State, stubbed for a host build. The
 * State typedef itself is taken from the production source verbatim, so
 * it always declares every member the production code touches. */
typedef struct {GLuint program,fbo,current,history,next;GLint size,delta,valid_loc,shutter;int w,h,valid,ready;unsigned frame;double time;long cycle;float jitter[2];} BhTaa;
typedef struct {void *v;size_t n,cap;} BhspTable;
typedef struct {int n_events;void *ud;} BhspLearner;
typedef struct {char _opaque[256];} BhDirector;
typedef struct {char _opaque[64];} BhFlight;
typedef struct {char _opaque[64];} BhProbe;
typedef struct {char _opaque[64];} BhSceneFrame;
typedef struct {char _opaque[32];} BhGalaxyHost;
typedef struct {int shape, arms; float scale, pitch;} BhGalaxyGeometry;
typedef struct {char _opaque[64];} BhiPopulation;
typedef struct {char _opaque[16];} BhiClusterStar;
typedef struct {char _opaque[64];} BhiBody;
typedef struct {char _opaque[128];} BhPacerState;
typedef struct {char _opaque[512];} BhPost;
typedef struct {bool ready;} BhVoxelScene;
typedef struct {char _opaque[128];} BhTour;
typedef struct {char _opaque[128];} BhTourCamera;
#define BHI_LINE_MAX 48
#define BH_THERMAL_SIZE 1024
""".replace("@KERR_AUTO@", str(ROOT / "src/bh_kerr_auto.h"))
    trial = re.search(r"^#define BHSP_TRIAL_N .*$", (ROOT / "src/bh_specialize.h").read_text(), re.MULTILINE)
    pre += trial.group(0) + "\n"
    pre += state_def + "\n"
    pre += """static struct {int i,n;GLuint fbo,tex;float *acc,*row;} g_cap;
static int current=1, calls=0, terminated=0, joined=0, voxel_freed=0, cells_freed=0;
static void dispatch(void){assert(current && !terminated);calls++;}
static void bh_cells_free(void){dispatch();cells_freed++;}
static void bh_voxel_free(BhVoxelScene *voxel){
 dispatch();   /* the second, comparison scene is freed too, set up or not */
 if(voxel->ready)voxel_freed++;
}
static void *bake(void *arg){
 State *s=arg;
 s->kerr.data=malloc(sizeof(float));
 assert(s->kerr.data);
 /* A long-running bake: only the cancel flag may stop it. Without the
  * cancel store in free_blackhole the join below would never return. */
 while(!atomic_load_explicit(&s->kerr.cancel,memory_order_relaxed)){
  struct timespec ts={0,1000000};nanosleep(&ts,NULL);
 }
 return NULL;
}
static int join_bake(pthread_t worker,void **result){
 int status=pthread_join(worker,result);
 assert(status==0);
 joined++;
 return status;
}
#define pthread_join join_bake
#define glDeleteVertexArrays(n,x) dispatch()
#define glDeleteRenderbuffers(n,x) dispatch()
#define glDeleteProgram(x) dispatch()
#define glDeleteFramebuffers(n,x) dispatch()
#define glDeleteTextures(n,x) dispatch()
#define glDeleteBuffers(n,x) dispatch()
#define bho_release() dispatch()
#define bh_hud_release() dispatch()
#define bh_sample_release(q,n) dispatch()
#define bh_film_free() dispatch()
#define bh_bench_frame(w,h) dispatch()
#define bhsp_learner_free(l) ((void)0)
#define bhsp_table_free(t) ((void)0)
#define bhsp_merged_free(names,count) ((void)0)
/* The harness releases these through its own cleanup helpers, whose names
 * and argument types have changed across releases. Stub them as no-ops so
 * the mock never depends on a member name that may not exist. */
#define drop_keyboard(a) ((void)(a))
#define drop_pointer(a) ((void)(a))
#define wp_viewport_destroy(x) ((void)0)
#define wp_viewporter_destroy(x) ((void)0)
#define wl_proxy_destroy(x) ((void)0)
#define wl_callback_destroy(x) ((void)0)
#define wl_compositor_destroy(x) ((void)0)
#define wl_display_disconnect(x) ((void)0)
#define wl_egl_window_destroy(x) ((void)0)
#define wl_registry_destroy(x) ((void)0)
#define wl_seat_destroy(x) ((void)0)
#define wl_surface_destroy(x) ((void)0)
#define wl_keyboard_destroy(x) ((void)0)
#define wl_pointer_destroy(x) ((void)0)
#define wl_output_destroy(x) ((void)0)
#define wl_output_release(x) ((void)0)
#define xdg_wm_base_destroy(x) ((void)0)
#define xdg_surface_destroy(x) ((void)0)
#define xdg_toplevel_destroy(x) ((void)0)
#define zwlr_layer_shell_v1_destroy(x) ((void)0)
#define zwlr_layer_surface_v1_destroy(x) ((void)0)
#define wl_keyboard_release(x) ((void)0)
#define wl_pointer_release(x) ((void)0)
#define wl_seat_release(x) ((void)0)
#define wl_keyboard_get_version(x) (0)
#define wl_pointer_get_version(x) (0)
#define wl_seat_get_version(x) (0)
#define wl_output_get_version(x) (0)
#define zwlr_layer_shell_v1_get_version(x) (0)
#define WL_KEYBOARD_RELEASE_SINCE_VERSION 999
#define WL_POINTER_RELEASE_SINCE_VERSION 999
#define WL_SEAT_RELEASE_SINCE_VERSION 999
#define WL_OUTPUT_RELEASE_SINCE_VERSION 999
#define ZWLR_LAYER_SHELL_V1_DESTROY_SINCE_VERSION 999
#define EGL_NO_CONTEXT 0
#define EGL_NO_SURFACE 0
#define EGL_NO_DISPLAY 0
#define eglMakeCurrent(d,s,t,c) (current=!!(c),1)
#define eglDestroyContext(d,c) assert(!current)
#define eglDestroySurface(d,s) assert(!current)
#define eglTerminate(d) (terminated=1)
"""
    stubbed = {
        "wl_keyboard_get_version",
        "wl_pointer_get_version",
        "wl_seat_get_version",
        "wl_output_get_version",
        "zwlr_layer_shell_v1_get_version",
    }
    pre += "\n".join(
        "#define " + name + "(x) ((void)0)" for name in wl if name not in stubbed
    )
    pre += (
        "\nstruct app {bool configured;ModeInfo mi;"
        + "".join("void *" + f + ";" for f in fields)
        + "};\n"
    )
    pre += (
        release
        + "\nstatic struct {void (*free_cb)(ModeInfo*);} table={free_blackhole}, *hack=&table;\n"
    )
    pre += fini
    pre += (
        """
static struct app a;
static void simulated_exit(int code){
    assert(code==0);current=0;terminated=1;
    app_fini(&a); /* vendor exit handler precedes our registered fallback */
}
#define exit simulated_exit
static void ncz_harness_die(int code){app_fini(&a);simulated_exit(code);}
int main(void){
 a.configured=true;a.egl_context=(void*)1;a.egl_display=(void*)1;
 State *s=calloc(1,sizeof(State));assert(s);
 a.mi.data=s;g_cap.n=1;
 s->voxel.ready=true;
 assert(pthread_create(&s->kerr.worker,NULL,bake,s)==0);
 s->kerr.running=1;
"""
        + completion
        + """
 assert(calls>0 && joined==1 && voxel_freed==1 && cells_freed==1);int before=calls;
 free_blackhole(&a.mi);app_fini(&a);
 assert(calls==before && a.mi.data==NULL && !a.configured);
 return 0;
}
"""
    )
    c = tmp_path / "shutdown.c"
    c.write_text(pre)
    exe = tmp_path / "shutdown"
    subprocess.run(["cc", "-std=c11", "-pthread", str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
