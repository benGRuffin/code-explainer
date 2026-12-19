# Initial plan: Code Explainer

**Date written:** 2026-12-18, before any code was written.

**Pathway:** a new, independent application project. It starts from an empty
folder today. It is not an extension of existing code.

**Who wrote this plan:** drafted by Claude (an AI assistant) from the project
owner's requirements. See `CONTRIBUTIONS.md` for who did what.

## Problem and intended user

Beginning programmers often get stuck on code they did not write. They can read
each line but cannot see how the program *moves*: which line runs next, when a
loop stops, what `break` skips. The intended user is a student who has a short
Python program in front of them and wants to see how it runs.

## What it does

Paste a Python program and get, side by side:

1. the code, with line numbers and highlighting;
2. a plain walkthrough of each line;
3. a flowchart of how it runs;
4. links between all three: click a line and its box and explanation light up,
   click a box and its lines light up;
5. a switch between beginner and technical wording.

The flowchart and the analysis come from an algorithm in this repository. Only
the wording of the explanations comes from an AI service, and the app must still
be useful when that service is missing.

## Language decisions

- **The app is written in C++23**, with the course's compiler (CLion's bundled
  MinGW). An earlier idea was to write it in Python and use Python's built-in
  `ast` module. That was dropped before any code was written. Writing it in C++
  means writing the tokenizer and the parser by hand.
- **The code it explains is Python**, one file at a time, functions and
  top-level code.

Not supported in version 1: other languages, class inheritance, `try`/`except`
flow, generators, `async`, `match`. These must give a warning and partial
output, never a crash.

## Course concepts and where they will be used

| Concept | Where | Why it is needed |
|---|---|---|
| Trees and recursion | `src/parser.cpp` | Python code is nested. A recursive-descent parser turns it into a syntax tree. |
| Stacks | `src/lexer.cpp`, `src/cfg.cpp`, `src/analysis.cpp` | Indentation levels, the innermost loop for `break`/`continue`, and the depth-first search. |
| Graphs (adjacency list) | `src/cfg.cpp` | The control-flow graph: boxes are nodes, "what can run next" is a directed edge. |
| Graph search | `src/analysis.cpp` | Depth-first search finds unreachable code and back edges (loops). |
| Hashing | `src/cfg.cpp`, `src/explain.cpp` | Maps from a line to its node, and a cache of explanations. |
| Linked list | `src/explain.cpp` | Keeps the cache in least-recently-used order so it has a size limit. |

## Main component to implement

The path from text to graph, with no library doing the work:

```
text -> tokens -> syntax tree -> control-flow graph -> analysis -> Mermaid text
```

- `if` makes a condition node with a True edge and a False edge, and a merge
  node where the branches meet again.
- `for` and `while` make a header node, a back edge and an exit edge.
- `break`, `continue` and `return` connect using a stack of the loops we are in.
- Depth-first search from the start marks what can be reached.
- Cyclomatic complexity is E - N + 2, counted once per function and only over
  reachable nodes.

## Success criteria

1. The graph is correct for if/elif/else, for, while, break, continue and return.
2. Every executable line maps to exactly one explanation and one diagram node.
3. A 50-line function is analysed in under 5 seconds, not counting the AI call.
4. Invalid Python gives a clear error that names the line.
5. Unreachable code is flagged and a complexity number is shown.
6. If the AI call fails, the diagram still shows; if the diagram fails, the
   explanations still show.

## Milestones

1. Tokenizer and parser, with tests.
2. Control-flow graph: `if` first, then loops, then `break`/`continue`/`return`.
   Tests alongside each.
3. Depth-first search analysis and complexity.
4. Mermaid text, with code escaped safely.
5. Explanations, with the AI call replaced by a fake in tests.
6. Web server and page, linked highlighting.
7. Full test run, sample programs, check in a real browser.
8. README last.

Stretch goals (step-through, export, bug flags) only after all of that works.

## Tests planned

One command runs everything. Planned cases: simple if/else; for loop with an
accumulator; nested loops with break and continue; empty input; one-line code and
ten-level nesting; a syntax error; try/except; AI timeout and bad key; a statement
after return. Each is documented with input, expected, actual and steps.

## Risks

| Risk | Plan |
|---|---|
| A hand-written parser accepts bad code or rejects good code | Compare it against the real Python parser on a large set of files. |
| Pasted code is hostile (very deep nesting, HTML, quotes) | Limit size and depth, escape every label, never run the code. |
| There is no official Claude library for C++ | Call the web API through the `curl` program, behind an interface that tests can replace. |
| A grader has no AI key | Ship saved explanations for the built-in examples. |
