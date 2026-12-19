# Development log

## 12/3/2026

- Wrote `docs/initial-plan.md` before any code.
- I chose to use C++ as it is the most comfortable language for me to use.

## 12/5/2026 - 12/12/2026

Wrote the tokenizer and parser. A hand-written parser can be
wrong in ways its author does not think of, so a checking tool compares it with
Python's own parser. On 12,000 real files, they agreed on every statement.

Two problems with the compiler, both from GCC 13 on Windows: it has no `<print>` header,
so the code uses `<format>` and `std::cout`. It also defines one library function twice
in static builds, so the linker is told to accept that (see `CMakeLists.txt`).

## 12/16/2026 - 12/18/2026

**The graph.** `if` first, then loops, then `break`, `continue` and `return`, each with
its tests. Then the depth-first search and the complexity number.

**Flowchart text.** A test with broken text found a real bug: a letter cut off at the end
of the file made the tokenizer read past the end. Fixed.

**The server and the page.** The first link failed with "relocation truncated to fit".
The cause was the size of cpp-httplib's debug information. Tried four other compiler
settings and kept `-Og`, which makes it smaller and still works with the debugger.

Then opened the page in a browser for the first time. The code and the explanations were
linked, but the flowchart was not, although all 69 tests had passed. Mermaid 13 stores
the names of boxes in a different place than older versions. After the fix, real clicks
worked from all three sides.

**Comparing with real runs.** Wrote a tool that runs the sample programs in Python with
tracing on and checks that each step is an arrow in the flowchart. At first it reported
13 problems. All of them were in the tool: it did not know that a `def` line belongs to
the function's own chart, that two statements can share a line, or that Python runs a
class body as a call. After fixing the tool, 3,214 steps matched. Then removed arrows on
purpose, to make sure that the tool can fail. It can.

**The app that started twice.** A second copy did not report that the port was in use.
Wrote a test that failed, then fixed it.

**A line that got lost.** While reading the graph code again, `else: x = 1` on one line
looked wrong. A test showed that the line had no explanation. Fixed, then compared our
list of lines with Python's on 4,000 files. All 307,549 lines agreed.

**Screenshots.** One showed that `>=` was still drawn as `≥` in the walkthrough. Fixed,
and took that picture again.

**A change of direction: no AI in the app.** The plan was to send pasted code to an AI
service for its explanations. That worked up to the point of needing a paid key, but it
was not wanted in this project, so it was taken out: the web call, the key, the settings
and the memory of recent answers. Fixed rules now write the explanations from the syntax
tree. The app got simpler, works offline and needs no key. The price is that a rule can
say what a line does, but not why it is there. Ran the rules on the same 4,000 files:
every line got an explanation in both wordings.

## Changes from the plan

- Explanations come from fixed rules instead of an AI service. The four examples keep
  explanations that were written in advance, in both wordings.
- The linked list is gone, because only the memory of AI answers used it.
- Added two comparisons with real Python that were not in the plan: tracing real runs,
  and comparing the list of lines.
- The stretch goals (stepping through a program, exporting, pointing out bugs) were not
  started.

## Not done

- Not tested on macOS or Linux.
