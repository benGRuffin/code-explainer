# Tests

All results below are from 2026-12-18 on Windows 11 with CLion's bundled MinGW
(GCC 13.1).

**Run everything:** in CLion, choose **all_tests** and press Run. Or, in CLion's
terminal, after a build:

```powershell
.\cmake-build-debug\all_tests.exe
```

Last result: **70 of 70 tests passed, 13,609 checks.**

**Run one case:** add `-tc="*9*"` to run the tests with that number in their name.

**Repeat one by hand:** start **code_explainer**, open <http://localhost:8277>, paste
the sample file into the code box, and press **Explain code**.

## The nine main cases

Samples are in `tests/samples/`.

| # | Kind | Input | Expected | Actual | Result |
|---|---|---|---|---|---|
| 1 | Normal | `01_if_else.py` | 1 condition, 2 branches, 1 merge | 1 condition with a True and a False edge, 1 merge, complexity 2 | Pass |
| 2 | Normal | `02_for_accumulator.py` | Loop header, back edge, exit edge | 1 loop, 1 back edge, 1 "done" edge, complexity 2 | Pass |
| 3 | Normal | `03_nested_loops.py` | `break` and `continue` belong to the right loop | Inner `continue` goes to the inner header, inner `break` to the line after the inner loop, outer `break` to the last line. 2 loops, complexity 6 | Pass |
| 4 | Boundary | Nothing, blank lines, or only a comment | A friendly message, not an error | "There is no code to explain yet. Paste some Python, or choose an example." | Pass |
| 5 | Boundary | `print("hi")`, and `05_ten_levels.py` | Both work | 1 line with complexity 1, and 12 lines with complexity 11 | Pass |
| 6 | Invalid input | `06_syntax_error.py` | The message names line 3 | "Line 3: expected ':' to finish this 'if' line, but found the end of the line." | Pass |
| 7 | Not supported | `07_try_except.py` | A warning and a partial chart | "line 3: try/except is not supported yet, so lines 3-7 are drawn as one box." The loop around it is still drawn. | Pass |
| 8 | Boundary | `else: c = 2` on one line | Line 2 has its own explanation and its own box | Lines 1 to 4 are all listed, and the box of line 2 says `c = 2` | Pass |
| 9 | Normal | `09_after_return.py` | Code after `return` is flagged | Lines 3, 4 and 5 can never run. They do not change the complexity, which is 1. | Pass |

Case 8 failed at first. See "Problems found by testing" below.

The explanations have 12 tests of their own, in `tests/test_explain.cpp`. Some of them:

| Input | Expected, and actual | Result |
|---|---|---|
| `total = 0` | "Sets `total` to `0`." | Pass |
| `if a >= 90:` | "Asks a yes-or-no question: is `a` at least `90`? If yes, the indented lines below run. If no, they are skipped." | Pass |
| `for i in range(5):` | "Starts a loop. `i` counts up from `0` and stops before `5`." | Pass |
| The same loop, in a program that makes its own `range` | The sentence does not claim to know how that `range` counts | Pass |
| Text with a backtick in it, or 500 letters long | A sentence that is still short and readable | Pass |

## Success criteria from the plan

| Criterion | How it was checked | Result |
|---|---|---|
| The graph is right for if, loops, break, continue and return | Ran 14 programs in real Python with tracing on, and compared every step with the arrows in the chart | 3,214 steps, and all of them are arrows in the chart |
| Every line has one box and one explanation, in both wordings | Compared with Python's own list of statements, for 4,000 files that come with Python and Anaconda | All 307,549 lines agree |
| A 50-line function takes under 5 seconds | Timed in `all_tests` | About 5 milliseconds |
| Invalid Python gives an error that names the line | Case 6 | Pass |
| Unreachable code and complexity are shown | Case 9. Complexity was also compared with counting decisions, on 500 random programs | Pass |
| The walkthrough still works if the drawing fails | A drawing failure forced in the browser | Pass |

Can the tracing check fail at all? To find out, 193 arrows were removed, one at a
time. The check noticed 190. The other 3 are arrows that those runs never take.

To repeat the tracing check, with the app running and Python 3 installed:

```powershell
python tools/check_with_trace.py http://localhost:8277 (Get-ChildItem tests/samples/programs/*.py).FullName
```

This runs only the 8 programs in that folder. The other 6 of the 14 were the four
built-in examples and samples 1 and 2.

To repeat the comparison of lines, use any folder of Python files:

```powershell
python tools/compare_lines.py http://localhost:8277 C:\path\to\python\Lib --limit 4000
```

It allows for two rules of the app: text on its own counts as a comment, and a line
shared by two statements belongs to the first one.

The parser was compared with Python's own in a similar way, by
`tools/compare_with_python.py`. On 12,000 files (2,060,171 statements) the two agreed
on every one. On 6,000 files that were damaged on purpose, they disagreed about 2.
Both use `from __future__` in a way Python does not allow and this parser accepts.

## Checked in a real browser

Done in the Claude desktop app's built-in browser and in Microsoft Edge.

| Check | Result |
|---|---|
| Real clicks on a code line, an explanation and a box | The other two light up each time |
| Every line of 19 programs, from all three sides, in both wordings (1,344 selections) | One line, one explanation and one box each time. A `try` box lights all the lines it stands for, as intended. |
| Pasted code with HTML in it, `<img src=x onerror=...>` | Shown as plain text. Nothing runs. |
| Switch between Beginner and Technical | The wording changes at once, and the chosen line stays yellow |
| Edit the code after explaining it | The old results turn pale, with a note to press Explain code |
| The app is stopped while the page is open | "The app is not answering. Check that it is still running, then try again." |
| Windows 1440, 1280, 1000 and 390 pixels wide | Everything fits, with no sideways scrolling of the page |

## Problems found by testing

| Found by | Before | Cause | After |
|---|---|---|---|
| Clicking in the browser. All 69 tests had passed. | Clicking a line lit up the explanation, but never the box | The page looked for a box's name in the place where older Mermaid versions put it. Version 13 uses `data-id`. | Works from all three sides, and a missing box is now reported in the console |
| Starting the app twice | Both copies started on port 8277, and the browser could reach either one | cpp-httplib lets programs share a port unless told not to | The second copy says the port is in use. The new test failed on the old code and passes now. |
| Reading the graph code again, then writing a test | In `else: x = 1` on one line, the line had no explanation and no box of its own | `else` claimed the line before the statement did | Both get one. This is case 8. |
| The test with broken text | A letter cut off at the end of the file stopped the app with an internal error | The tokenizer read past the end of the text | A clear message |
| Looking at the page | The wide flowchart began off screen, and `>=` was drawn as `≥` | No fit to the panel, and a feature of the code font | The chart shrinks to fit, and code shows as typed |

### One of these in detail: the app that started twice

1. **Noticed.** While checking the "port is in use" message, the second copy did not
   show it. It printed "Code Explainer is running" instead.
2. **Looked.** `netstat` listed two programs listening on `127.0.0.1:8277`.
3. **Cause.** The library's `default_socket_options` turns on address sharing. On
   Windows that lets two programs use one port at the same time.
4. **Test first.** A new test starts a second server on a used port and expects it to
   be refused. On the old code, it failed.
5. **Fix.** `addRoutes` in `src/server.cpp` now asks for the port exclusively. The
   test passes, and so do all the others.
