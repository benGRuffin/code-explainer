"""Checks the C++ parser against Python's own parser.

Usage:
    python tools/compare_with_python.py DUMP_TREE_EXE FOLDER [--limit N] [--mutate N]

Every .py file under FOLDER goes through both parsers. They must agree on
whether the file is valid and, if it is, on every statement: its kind, its
nesting, its first line and its last line.

--mutate N also makes N broken copies of small files (one token deleted,
doubled or swapped) and checks that both parsers accept or reject each copy.

This is a developer check. The app itself does not need Python.
"""

import argparse
import ast
import io
import pathlib
import random
import subprocess
import sys
import tempfile
import tokenize
import warnings

warnings.simplefilter("ignore")

KINDS = {
    ast.If: "if", ast.While: "while", ast.For: "for", ast.AsyncFor: "for",
    ast.With: "with", ast.AsyncWith: "with", ast.FunctionDef: "def",
    ast.AsyncFunctionDef: "def", ast.ClassDef: "class", ast.Return: "return",
    ast.Break: "break", ast.Continue: "continue", ast.Raise: "raise",
    ast.Try: "try", ast.TryStar: "try", ast.Match: "match",
}


def dump(body, depth, lines, out):
    for node in body:
        first = min([node.lineno] + [d.lineno for d in getattr(node, "decorator_list", [])])
        out.append(f"{depth} {KINDS.get(type(node), 'simple')} {first} {node.end_lineno}")
        if isinstance(node, ast.If):
            dump(node.body, depth + 1, lines, out)
            while len(node.orelse) == 1 and isinstance(node.orelse[0], ast.If) and is_elif(node.orelse[0], lines):
                node = node.orelse[0]
                out.append(f"{depth} clause {node.lineno} 0")
                dump(node.body, depth + 1, lines, out)
            dump_else(node.orelse, depth, lines, out)
        elif isinstance(node, (ast.Try, ast.TryStar)):
            dump(node.body, depth + 1, lines, out)
            for handler in node.handlers:
                out.append(f"{depth} clause {handler.lineno} 0")
                dump(handler.body, depth + 1, lines, out)
            if node.finalbody:
                out.append(f"{depth} clause finally 0")
                dump(node.finalbody, depth + 1, lines, out)
            dump_else(node.orelse, depth, lines, out)
        elif isinstance(node, ast.Match):
            for i, case in enumerate(node.cases):
                if i > 0:
                    out.append(f"{depth} clause case 0")
                dump(case.body, depth + 1, lines, out)
        elif hasattr(node, "body"):
            dump(node.body, depth + 1, lines, out)
            dump_else(getattr(node, "orelse", []), depth, lines, out)


def dump_else(body, depth, lines, out):
    if body:
        out.append(f"{depth} else 0 0")
        dump(body, depth + 1, lines, out)


def is_elif(node, lines):
    return lines[node.lineno - 1].encode()[node.col_offset:].startswith(b"elif")


def python_result(source):
    try:
        compile(source, "<file>", "exec", dont_inherit=True)
        tree = ast.parse(source)
    except (SyntaxError, ValueError) as error:
        return None, f"{getattr(error, 'lineno', None)} {getattr(error, 'msg', error)}"
    except (RecursionError, MemoryError):
        return None, "too deep"
    out = []
    dump(tree.body, 0, source.replace("\r\n", "\n").replace("\r", "\n").split("\n"), out)
    return out, ""


def cpp_results(exe, paths):
    text = subprocess.run([exe], input="\n".join(map(str, paths)), capture_output=True,
                          text=True, encoding="utf-8", check=True).stdout
    results, current = {}, None
    for line in text.splitlines():
        if line.startswith("FILE "):
            current = results.setdefault(line[5:], {"tree": [], "error": ""})
        elif line.startswith("ERROR "):
            current["error"] = line[6:]
        else:
            current["tree"].append(line)
    return results


def same(mine, theirs):
    if len(mine) != len(theirs):
        return False
    for a, b in zip(mine, theirs):
        if a == b:
            continue
        a, b = a.split(), b.split()
        # Python does not record where `finally` and `case` start.
        if a[1] == b[1] == "clause" and b[2] in ("finally", "case") and a[0] == b[0]:
            continue
        return False
    return True


def read(path):
    data = path.read_bytes()
    try:
        encoding, _ = tokenize.detect_encoding(io.BytesIO(data).readline)
        if encoding not in ("utf-8", "utf-8-sig"):
            return None
        return data.decode("utf-8-sig")
    except (SyntaxError, UnicodeDecodeError):
        return None


def mutate(source, rng):
    tokens = [t for t in tokenize.generate_tokens(io.StringIO(source).readline)
              if t.string.strip() and t.type != tokenize.COMMENT]
    lines = source.splitlines(keepends=True)
    starts = [0]
    for line in lines:
        starts.append(starts[-1] + len(line))

    def span(t):
        return starts[t.start[0] - 1] + t.start[1], starts[t.end[0] - 1] + t.end[1]

    begin, end = span(rng.choice(tokens))
    other_begin, other_end = span(rng.choice(tokens))
    action = rng.choice(["delete", "double", "replace"])
    if action == "delete":
        return source[:begin] + source[end:]
    if action == "double":
        return source[:end] + " " + source[begin:end] + source[end:]
    return source[:begin] + source[other_begin:other_end] + source[end:]


def compare(exe, sources, show):
    """sources: {path: text}. Prints disagreements and returns the counts."""
    counts = {"files": 0, "valid": 0, "invalid": 0, "statements": 0, "disagree": 0, "line differs": 0}
    results = cpp_results(exe, sources)
    for path, source in sources.items():
        mine = results[str(path)]
        tree, error = python_result(source)
        counts["files"] += 1
        counts["valid" if tree is not None else "invalid"] += 1
        counts["statements"] += len(tree or [])
        if (tree is None) != bool(mine["error"]):
            problem = "accept/reject"
        elif tree is not None and not same(mine["tree"], tree):
            problem = "different tree"
        else:
            if tree is None and mine["error"].split()[0] != error.split()[0]:
                counts["line differs"] += 1
            continue
        counts["disagree"] += 1
        if counts["disagree"] <= show:
            print(f"{problem}: {path}\n    C++:    {mine['error'] or 'valid'}\n    Python: {error or 'valid'}")
            if problem == "different tree":
                pairs = list(zip(mine["tree"] + ["(end)"], tree + ["(end)"]))
                print("    first difference:", next((p for p in pairs if p[0] != p[1]), "length"))
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("exe", type=lambda p: pathlib.Path(p).resolve())
    parser.add_argument("folder", type=pathlib.Path)
    parser.add_argument("--limit", type=int, default=1_000_000)
    parser.add_argument("--mutate", type=int, default=0)
    parser.add_argument("--seed", type=int, default=277)
    parser.add_argument("--show", type=int, default=15)
    args = parser.parse_args()
    sys.setrecursionlimit(5000)

    sources = {}
    for path in sorted(args.folder.rglob("*.py")):
        if len(sources) >= args.limit:
            break
        text = read(path)
        if text is not None:
            sources[path] = text
    counts = compare(args.exe, sources, args.show)
    print("real files:", counts)
    failed = counts["disagree"]

    if args.mutate:
        rng = random.Random(args.seed)
        small = [s for s in sources.values() if 200 < len(s) < 4000 and python_result(s)[0]]
        with tempfile.TemporaryDirectory() as folder:
            broken = {}
            while len(broken) < args.mutate:
                text = mutate(rng.choice(small), rng)
                path = pathlib.Path(folder, f"m{len(broken)}.py")
                path.write_bytes(text.encode("utf-8"))
                broken[path] = text
            counts = compare(args.exe, broken, 0 if args.show == 0 else args.show)
            print("broken copies:", counts)
            failed += counts["disagree"]
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
