"""Optional check: does a real run follow the arrows in our flowchart?

Runs each program in Python with tracing on, which reports every line as it
happens, and checks that each step from one line to the next is an arrow in the
graph that the app made. Nothing here is part of the app, which never runs the
code it explains.

Only use this on programs you trust, such as the ones in this project.

    python tools/check_with_trace.py http://localhost:8277 tests/samples/programs/*.py
"""
import contextlib
import inspect
import io
import json
import sys
import urllib.request


def analyze(server, code):
    request = urllib.request.Request(
        server + "/api/analyze",
        data=json.dumps({"code": code}).encode(),
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(request) as reply:
        return json.load(reply)


def run_and_record(code, name):
    """Returns (first line, lines that ran) for each call of a function."""
    calls = []
    lists = {}  # frame -> where its lines are recorded

    def trace(frame, event, _):
        if frame.f_code.co_filename != name:
            return None
        kind = frame.f_code.co_name
        if kind.startswith("<") and kind != "<module>":
            return None  # a lambda or a comprehension, which is part of one line
        is_class = kind != "<module>" and not frame.f_code.co_flags & inspect.CO_OPTIMIZED
        if is_class:  # Python runs a class body as a call; our graph draws it in place
            lines = lists[frame.f_back]
        else:
            lines = []
            calls.append((None if kind == "<module>" else frame.f_code.co_firstlineno, lines))
        lists[frame] = lines

        def step(inner, what, _arg):
            if what == "line":
                lines.append(inner.f_lineno)
            return step

        return step

    program = compile(code, name, "exec")
    with contextlib.redirect_stdout(io.StringIO()):
        sys.settrace(trace)
        try:
            exec(program, {"__name__": "__main__"})
        finally:
            sys.settrace(None)
    return calls


def follow(result):
    """Finds, for each node, the nodes that a trace could show right after it."""
    arrows = {}
    # A trace reports lines, so it can only show the node that each line belongs
    # to. It cannot show meeting points, or a second statement on the same line.
    visible = set(result["nodeOfLine"].values())
    for graph in result["graphs"]:
        for node in graph["nodes"]:
            arrows[node["id"]] = []
            if node["kind"] == "end":
                visible.add(node["id"])
        for edge in graph["edges"]:
            arrows[edge["from"]].append(edge["to"])

    def after(node):
        found, waiting, seen = set(), list(arrows[node]), set()
        while waiting:
            n = waiting.pop()
            if n in seen:
                continue
            seen.add(n)
            if n in visible:
                found.add(n)
            else:
                waiting.extend(arrows[n])
        return found

    return {node: after(node) for node in arrows}


def check(server, path):
    with open(path, encoding="utf-8") as file:
        code = file.read()
    result = analyze(server, code)
    allowed = follow(result)
    node_of = result["nodeOfLine"]
    steps = problems = 0
    for first_line, lines in run_and_record(code, path):
        # A def line belongs to its function's graph, and the rest to the main one.
        graph = "g0" if first_line is None else node_of[str(first_line)].split("n")[0]
        nodes = [graph + "n0"]  # Start
        for line in lines:
            node = node_of.get(str(line))
            # One statement may report several of its lines, or one line twice.
            # Other graphs' nodes are def lines, which only create the function.
            if node and node.split("n")[0] == graph and nodes[-1] != node:
                nodes.append(node)
        nodes.append(graph + "n1")  # End
        for before, after in zip(nodes, nodes[1:]):
            steps += 1
            if after not in allowed[before]:
                problems += 1
                print(f"  {path}: a run went from {before} to {after}, but there is no arrow")
    print(f"{path}: {steps} steps, {problems} without an arrow")
    return problems


if __name__ == "__main__":
    sys.exit(1 if sum([check(sys.argv[1], path) for path in sys.argv[2:]]) else 0)
