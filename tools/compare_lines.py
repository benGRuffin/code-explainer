"""Optional check: does every line of code get one explanation and one box?

Python's own parser says where each statement starts. This compares that list with
the list of lines that the app explains, and checks that each of those lines has
exactly one box, and that the box points back to the line.

Two rules of the app are allowed for:
  - text on its own, which does nothing, counts as a comment;
  - a line that is shared by two statements belongs to the first one.

Start the app, then:

    python tools/compare_lines.py http://localhost:8277 FOLDER --limit 1000

The files are only read, never run.
"""
import argparse
import ast
import http.client
import json
import pathlib
import random
import urllib.parse
import warnings

warnings.simplefilter("ignore")  # about odd but legal code in the files


def lines_according_to_python(tree):
    lines = set()
    for node in ast.walk(tree):
        if isinstance(node, (ast.Try, ast.TryStar)):
            continue  # the word `try` alone does nothing
        if isinstance(node, ast.Expr) and isinstance(getattr(node.value, "value", None), str):
            continue
        if isinstance(node, (ast.stmt, ast.ExceptHandler)):
            decorators = [d.lineno for d in getattr(node, "decorator_list", [])]
            lines.add(min([node.lineno, *decorators]))
    return lines


def problem(expected, result):
    """Says what is wrong, or returns None."""
    if not result["ok"]:
        return f"refused: {result['error']}"
    found = [entry["line"] for entry in result["lines"]]
    if len(found) != len(set(found)):
        return "a line is explained twice"
    inside = {n for entry in result["lines"]
              for n in range(entry["line"] + 1, entry["lastLine"] + 1)}
    expected = expected - (inside - set(found))
    if expected != set(found):
        return f"missing {sorted(expected - set(found))[:5]}, extra {sorted(set(found) - expected)[:5]}"
    boxes = {}
    for graph in result["graphs"]:
        for node in graph["nodes"]:
            if node["id"] in boxes:
                return f"two boxes are named {node['id']}"
            boxes[node["id"]] = node["lines"]
    for entry in result["lines"]:
        line, node = entry["line"], entry["node"]
        if not entry["beginner"] or not entry["technical"]:
            return f"line {line} has no explanation"
        if result["nodeOfLine"][str(line)] != node or line not in boxes[node]:
            return f"line {line} and its box {node} do not point at each other"
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("server")
    parser.add_argument("folder", type=pathlib.Path)
    parser.add_argument("--limit", type=int, default=1000)
    args = parser.parse_args()

    files = sorted(args.folder.rglob("*.py"))
    random.Random(1).shuffle(files)
    connection = http.client.HTTPConnection(urllib.parse.urlsplit(args.server).netloc)
    checked = agreed = lines = 0
    for path in files:
        if checked == args.limit:
            break
        try:
            code = path.read_text(encoding="utf-8")
            expected = lines_according_to_python(ast.parse(code))
        except (SyntaxError, ValueError, OSError):
            continue  # Python itself cannot read it
        if len(code.encode()) > 90_000 or code.count("\n") > 1990:
            continue  # over the app's limit
        connection.request("POST", "/api/analyze", json.dumps({"code": code}),
                           {"Content-Type": "application/json"})
        wrong = problem(expected, json.loads(connection.getresponse().read()))
        checked += 1
        lines += len(expected)
        agreed += wrong is None
        if wrong:
            print(f"{path}: {wrong}")
    print(f"{agreed} of {checked} files agree, {lines} lines")


if __name__ == "__main__":
    main()
