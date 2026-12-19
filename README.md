# Code Explainer

Paste a Python program. See what each line does, and a flowchart of how it runs.
Click a line, an explanation or a box, and the other two light up.

![The app with line 6 selected: the code line, its explanation and its box in the flowchart are all yellow](docs/images/linked.png)

It is for students who can read each line of a program but cannot yet see how it
*moves*: which line comes next, when a loop stops, what `break` skips.

The app is written in C++23. The flowchart and the explanations both come from
algorithms in this repository. **It needs no account, no key and no internet**, and
the code you paste stays on your computer.

The finished version is the one tagged `v1.0`.

## Run it in CLion

You need CLion with its bundled MinGW compiler. All libraries are already in this
repository.

1. **File > Open**, and choose this folder. If CLion asks, trust the project and
   accept the suggested *Debug* profile.
2. Wait for CMake to finish loading.
3. At the top right, choose **code_explainer** and press **Run**. The first build
   takes about a minute.
4. Open <http://localhost:8277> in a browser.
5. Choose **Example code > Grades**, then click a line of the code.

Press **Stop** in CLion to quit. If the port is taken, the app says so. Add
`--port 8300` under *Run > Edit Configurations > Program arguments*.

### What you should see

| Try this | Expected |
|---|---|
| Example *Grades*, click line 6 | Line 6, "Asks a yes-or-no question..." and the diamond `if score >= 90` turn yellow |
| Switch to **Technical** | The same lines, in a programmer's words |
| Paste code with a missing `:` | "Line 2: expected ':' ...", and that line turns red |
| Paste your own program | Every line gets an explanation, worked out by fixed rules |

## Run the tests

In CLion, choose **all_tests** and press **Run**. That one program runs all 70
tests.

[docs/tests.md](docs/tests.md) lists the main cases with input, expected result,
actual result and steps. [docs/walkthrough.md](docs/walkthrough.md) shows the app
in numbered screenshots.

## How it works

```
text -> tokens -> syntax tree -> control-flow graph -> analysis -> flowchart text
        lexer      parser    |     cfg                  analysis     mermaid
                             |
                             +-> explanations
                                   explain
```

The pasted code is only ever read as text. **The app never runs it.**

### Data structures and algorithms

All of these are written in this project, on top of the C++ standard library.

| Course concept | Where | What it does here |
|---|---|---|
| Tree and recursion | `Parser` in [src/parser.cpp](src/parser.cpp), `LineExplainer` in [src/explain.cpp](src/explain.cpp) | Turns nested code into a syntax tree, then walks that tree to explain each line |
| Graph, as an adjacency list | `GraphBuilder` in [src/cfg.cpp](src/cfg.cpp) | Each step is a node. Each "this can run next" is an edge. |
| Depth-first search | `analyze` in [src/analysis.cpp](src/analysis.cpp) | Finds code that can never run, finds loops, and counts paths |
| Stacks | [src/lexer.cpp](src/lexer.cpp), [src/cfg.cpp](src/cfg.cpp), [src/analysis.cpp](src/analysis.cpp), [src/explain.cpp](src/explain.cpp) | Open indents and brackets, the loops around a `break`, and the path of the search |
| Hash map | `nodeOfLine` in [src/cfg.hpp](src/cfg.hpp) | Finds the box of any line at once, for the highlighting |

**The main component is the graph builder.** It carries a list of "loose ends":
edges that know where they start but not yet where they go. Each new statement ties
up the old ends and leaves its own.

- An `if` leaves one end for each branch. They meet again at a merge node.
- A loop sends its ends back to its header. That is the back edge.
- A `break` waits on the loop stack until the loop is closed. A `continue` goes to
  the header on top of that stack.
- A `return` goes to End and leaves no ends, so the code after it has no way in.

**The analysis** walks the graph from Start, depth first. Nodes it never reaches
can never run. An edge to a node that is still on the current path is a back edge,
so it marks a loop. Complexity is E - N + 2 (edges minus nodes plus 2), counted for
each function and only over code that can run. In plain words: decisions plus one.

**The explanations** come from rules, one for each kind of statement. A rule splits
the line into tokens again, finds its main parts outside all brackets, and fills in a
sentence. So `if score >= 90:` becomes "is `score` at least `90`?". The four built-in
examples have explanations that were written in advance, which can also say *why*.

### Time and space

The operation measured is *Explain code*. Let **n** be the
length of the code, and **N** and **E** the nodes and edges of its graph.

| Step | Time | Extra space |
|---|---|---|
| Read the text and build the tree | O(n) | O(n) for tokens and tree |
| Build the graph | O(n) on average, since each line is put in a hash map once | O(N + E) |
| Explain each line | O(n) on average. A test visits its line once for each operator that it looks for. | O(n) for the sentences |
| Depth-first search | O(N + E), plus O(B log B) to store B back edges in order | O(N) for colors and the stack |

A node has at most a few edges, so E grows with N, and N grows with n. Together
that is about O(n). Measured on this computer, in a Debug build:

| Lines of code | 250 | 500 | 1,000 | 2,000 |
|---|---|---|---|---|
| Time | 18 ms | 35 ms | 70 ms | 143 ms |

Twice the code takes twice the time. A 50-line function takes about 5 ms. To
repeat this, run `all_tests` and read the two "speed" results.

**The other design considered** was an adjacency matrix, a table with a cell for
every pair of nodes. It answers "is there an edge from A to B?" in one step. But the
app never asks that. It asks "where can A go next?", which takes N steps in a matrix
and only as many steps as there are edges in a list. A matrix for 2,000 nodes would
also hold 4 million cells for about 3,000 edges.

### Why fixed rules, and not an AI?

Because an explanation that is wrong is worse than none. An AI can miss an arrow or
make one up, and a beginner could not tell. Here the same code always gives the same
chart and the same sentences, for free and offline, and both can be tested.

The price is that a rule knows what a line does, but not what it is for. It can say
"Adds `score` to `total`", but not "this is how the average is worked out".

## What works, and what does not yet

Works: `if`/`elif`/`else`, `for`, `while`, loop `else`, `break`, `continue`,
`return`, `raise`, `with`, functions, nested functions, and simple classes.

Limits:

- It explains **Python only**, one file at a time, up to 2,000 lines.
- Outside the four examples, an explanation says what a line does, not why it is
  there. Rare kinds of lines get a general sentence, such as "Works out ... and
  stores the result in ...".
- These give a **warning and a partial chart**: `try`/`except` and `match` (drawn as
  one box), classes built from other classes, `async` and `yield`.
- "Can never run" is found from the shape of the code. `if False:` is noticed, but
  `if 1 > 2:` is not.
- Two statements on one line share one entry in the walkthrough.
- A few programs that Python rejects for rarer reasons are accepted here, such as a
  `from __future__` import in the wrong place.
- Built and tested on Windows 11 with CLion 2025.2.1 only.

## Libraries and credits

Everything listed is included in this repository with its license. Versions and
sources are in [third_party/README.md](third_party/README.md).

| Library | Its job |
|---|---|
| cpp-httplib | Web server |
| nlohmann/json | Reads and writes JSON |
| doctest | Runs the tests |
| CodeMirror 5 | Code box with colors and line numbers |
| Mermaid | Decides where the boxes go, and draws them. This project gives it the list of boxes and arrows. |

The examples and sample programs were written for this project and contain no real
people's data.

Claude, an AI, wrote the code while the app was being built. The finished app does not
use an AI. [CONTRIBUTIONS.md](CONTRIBUTIONS.md) says who did
what, [DEVLOG.md](DEVLOG.md) says what happened along the way, and
[docs/initial-plan.md](docs/initial-plan.md) is the plan from before the first line
of code.
