# Walkthrough in screenshots

These are real pictures of the app, taken on 2026-12-18. Only the pink numbers were
added. The text under each picture says how to get the same view. No key is needed.

## 1. The main use: one step, seen three ways

![Grades example with line 6 selected](images/1-linked.png)

**Do this:** choose **Example code > Grades**, then click line 6.

1. The line you clicked.
2. What it does, in plain words.
3. The same step in the flowchart. A diamond is a decision.
4. A dotted arrow goes back to the loop. This is a **back edge**, found by the
   depth-first search.

It works from any side: click the diamond, and line 6 lights up.

## 2. Technical wording, and `continue`

![Prime numbers example with line 14 selected, in technical wording](images/2-technical.png)

**Do this:** choose **Technical**, then **Example code > Prime numbers**, then click
line 14.

1. The switch between Beginner and Technical.
2. The `continue` box.
3. Its arrow goes straight back to the loop. The graph builder knows which loop, as it
   is the one on top of the **loop stack**.
4. The explanation says the same thing in words.

## 3. Your own code without a key, and a line that can never run

![A shipping function with an unreachable print](images/3-never-runs.png)

**Do this:** paste this code, press **Explain code**, then click line 5.

```python
def shipping(total):
    if total >= 50:
        return 0
    return 5
    print("done")

print(shipping(20))
```

1. Without a key, the app says so and says what to do. The rest still works.
2. Line 5 is marked "Can never run", because it comes after `return`.
3. In the flowchart, no arrow leads to its box. The search starts at Start and never
   gets there.
4. The complexity is 2: one decision plus one. The line that can never run does not
   count.

## 4. A mistake in the code

![An error message that names line 2](images/4-error.png)

**Do this:** paste this code and press **Explain code**.

```python
price = 12
if price > 10
    print("expensive")
```

1. The message names the line and says what is missing.
2. The line is marked in the code.

## 5. The tests

[run-transcript.txt](run-transcript.txt) is the unedited output of these commands,
typed in PowerShell in the project folder after a build:

```powershell
.\cmake-build-debug\all_tests.exe
```

```powershell
.\cmake-build-debug\all_tests.exe -s -tc="graph 1*,analysis 9*"
```

```powershell
.\cmake-build-debug\code_explainer.exe --port abc
```

The second command shows two tests in detail: each check, what it expected and what
it got.
