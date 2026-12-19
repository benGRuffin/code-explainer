# Code Explainer

Paste a Python program. See what each line does, and a flowchart of how it runs.
Click a line, an explanation or a box, and the other two light up.

![The app with line 6 selected: the code line, its explanation and its box in the flowchart are all yellow](docs/images/linked.png)

It is for students who can read each line of a program but cannot yet see how it
*moves*: which line comes next, when a loop stops, what `break` skips.

The app is written in C++23. The flowchart comes from an algorithm in this
repository, not from an AI. Only the wording of the explanations comes from an AI
service, and **you can try everything without a key or an account**: the four
built-in examples have saved explanations.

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
| Paste your own program without a key | The flowchart and analysis appear. A note says that explanations are off. |

## Run the tests

In CLion, choose **all_tests** and press **Run**. That one program runs all 72
tests. They need no key and no internet, because the AI call is replaced by a
fake.

[docs/tests.md](docs/tests.md) lists the main cases with input, expected result,
actual result and steps. [docs/walkthrough.md](docs/walkthrough.md) shows the app
in numbered screenshots.

## Turn on AI explanations

This is only needed for your own code, not for the examples.

1. Make an API key in the [Claude Console](https://platform.claude.com/). This is
   separate from a claude.ai subscription, and each use costs a little money.
2. Copy `.env.example` to a new file named `.env`.
3. Put your key after `ANTHROPIC_API_KEY=` and save. Then press **Try again** on the
   page. No restart is needed.

Good to know:

- Git ignores `.env`. Never share your key or commit it.
- The code you paste is sent to Anthropic to be explained.
- The default model is `claude-opus-5-5`. To use a cheaper one, set
  `CLAUDE_MODEL=claude-haiku-5-5` or `claude-sonnet-5-5` in `.env`.
- If a safety filter declines harmless code, the request asks Anthropic to try
  another model by itself (the `fallbacks` setting).

## How it works

```
text -> tokens -> syntax tree -> control-flow graph -> analysis -> flowchart text
        lexer      parser          cfg                  analysis     mermaid
```

The pasted code is only ever read as text. **The app never runs it.**

### Data structures and algorithms

All of these are written in this project, on top of the C++ standard library.

| Course concept | Where | What it does here |
|---|---|---|
| Tree and recursion | `Parser` in [src/parser.cpp](src/parser.cpp) | Turns nested code into a syntax tree |
| Graph, as an adjacency list | `GraphBuilder` in [src/cfg.cpp](src/cfg.cpp) | Each step is a node. Each "this can run next" is an edge. |
| Depth-first search | `analyze` in [src/analysis.cpp](src/analysis.cpp) | Finds code that can never run, finds loops, and counts paths |
| Stacks | [src/lexer.cpp](src/lexer.cpp), [src/cfg.cpp](src/cfg.cpp), [src/analysis.cpp](src/analysis.cpp) | Open indents and brackets, the loops around a `break`, and the path of the search |
| Hash map | `nodeOfLine` in [src/cfg.hpp](src/cfg.hpp) | Finds the box of any line at once, for the highlighting |
| Linked list and hash map | `LruCache` in [src/lru_cache.hpp](src/lru_cache.hpp) | Remembers recent AI answers, and drops the one unused for longest |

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

### Time and space

The operation measured is *Explain code* without the AI call. Let **n** be the
length of the code, and **N** and **E** the nodes and edges of its graph.

| Step | Time | Extra space |
|---|---|---|
| Read the text and build the tree | O(n) | O(n) for tokens and tree |
| Build the graph | O(n) on average, since each line is put in a hash map once | O(N + E) |
| Depth-first search | O(N + E), plus O(B log B) to store B back edges in order | O(N) for colors and the stack |

A node has at most a few edges, so E grows with N, and N grows with n. Together
that is about O(n). Measured on this computer, in a Debug build:

| Lines of code | 250 | 500 | 1,000 | 2,000 |
|---|---|---|---|---|
| Time | 20 ms | 41 ms | 78 ms | 160 ms |

Twice the code takes twice the time. A 50-line function takes about 5 ms. To
repeat this, run `all_tests` and read the two "speed" results.

**The other design considered** was an adjacency matrix, a table with a cell for
every pair of nodes. It answers "is there an edge from A to B?" in one step. But the
app never asks that. It asks "where can A go next?", which takes N steps in a matrix
and only as many steps as there are edges in a list. A matrix for 2,000 nodes would
also hold 4 million cells for about 3,000 edges.

### Why not ask the AI to draw the flowchart?

Because a flowchart that is wrong is worse than none. An AI can miss an edge or make
one up, and a beginner could not tell. The graph here follows fixed rules, so the
same code always gives the same chart, for free, offline, and it can be tested. The
AI does only what rules cannot: say in plain words what a line is for.

## What works, and what does not yet

Works: `if`/`elif`/`else`, `for`, `while`, loop `else`, `break`, `continue`,
`return`, `raise`, `with`, functions, nested functions, and simple classes.

Limits:

- It explains **Python only**, one file at a time, up to 2,000 lines. AI
  explanations cover up to 300 lines of code at a time.
- These give a **warning and a partial chart**: `try`/`except` and `match` (drawn as
  one box), classes built from other classes, `async` and `yield`.
- "Can never run" is found from the shape of the code. `if False:` is noticed, but
  `if 1 > 2:` is not.
- Two statements on one line share one explanation.
- A few programs that Python rejects for rarer reasons are accepted here, such as a
  `from __future__` import in the wrong place.
- **No real AI answer has been tested.** No key was used while building this. The
  request was sent to the real service with a made-up key and was refused with the
  right message. Everything after that point was tested with fake answers.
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

AI explanations call the Claude API through the `curl` program that comes with
Windows. The examples and sample programs were written for this project and contain
no real people's data.

Claude, an AI, wrote the code. [CONTRIBUTIONS.md](CONTRIBUTIONS.md) says who did
what, [DEVLOG.md](DEVLOG.md) says what happened along the way, and
[docs/initial-plan.md](docs/initial-plan.md) is the plan from before the first line
of code.
