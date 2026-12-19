# Development log

Times come from the commits (`git log`). All work so far was done on one day.

## 2026-12-18

**20:06, plan.** Wrote `docs/initial-plan.md` before any code.

**A change of direction, before any code.** The first idea was to write the app in
Python and use Python's own `ast` module to read the code. Benjamin chose C++ instead.
That made the project bigger, because the tokenizer and the parser had to be written by
hand. It also made them part of the project's own work.

**20:21, reading Python.** Wrote the tokenizer and parser. A hand-written parser can be
wrong in ways its author does not think of, so a checking tool compares it with
Python's own parser. On 12,000 real files, they agreed on every statement.

Two problems with the compiler, both from GCC 13 on Windows: it has no `<print>` header,
so the code uses `<format>` and `std::cout`. It also defines one library function twice
in static builds, so the linker is told to accept that (see `CMakeLists.txt`).

**20:23 to 20:24, the graph.** `if` first, then loops, then `break`, `continue` and
`return`, each with its tests. Then the depth-first search and the complexity number.

**20:29, flowchart text and explanations.** A test with broken text found a real bug: a
letter cut off at the end of the file made the tokenizer read past the end. Fixed.

Called the real AI service once with a made-up key, to check the connection. It was
refused, and the app showed the right message. No real key was used.

**20:43, the server and the page.** The first link failed with "relocation truncated to
fit". The cause was the size of cpp-httplib's debug information. Tried four other
compiler settings and kept `-Og`, which makes it smaller and still works with the debugger.

Then opened the page in a browser for the first time. The code and the explanations were
linked, but the flowchart was not, although all 69 tests had passed. Mermaid 13 stores
the names of boxes in a different place than older versions. After the fix, real clicks
worked from all three sides.

**20:46, comparing with real runs.** Wrote a tool that runs the sample programs in Python
with tracing on and checks that each step is an arrow in the flowchart. At first it
reported 13 problems. All of them were in the tool: it did not know that a `def` line
belongs to the function's own chart, that two statements can share a line, or that Python
runs a class body as a call. After fixing the tool, 3,214 steps matched. Then removed
arrows on purpose, to make sure that the tool can fail. It can.

**20:59, the app that started twice.** A second copy did not report that the port was in
use. Wrote a test that failed, then fixed it.

**21:01, a line that got lost.** While reading the graph code again, `else: x = 1` on one
line looked wrong. A test showed that the line had no explanation. Fixed, then compared
our list of lines with Python's on 4,000 files. All 307,549 lines agreed.

**21:03, screenshots.** One showed that `>=` was still drawn as `≥` in the walkthrough.
Fixed, and took that picture again.

## Changes from the plan

- The saved explanations cover four examples, each in both wordings.
- Added two comparisons with real Python that were not in the plan: tracing real runs,
  and comparing the list of lines.
- The stretch goals (stepping through a program, exporting, pointing out bugs) were not
  started.

## Not done

- No real AI answer has been tested, because no key was used.
- Not tested on macOS or Linux.
