"use strict";

// Everything on the page is built from one answer to /api/analyze. The server
// says which node each line belongs to, so the page never has to guess.

const $ = (id) => document.getElementById(id);

const KIND_LABELS = {
  condition: ["Decision", "decision"], loop: ["Loop", "loop"],
  return: ["Return", "exit"], raise: ["Error", "exit"],
  break: ["Leave the loop", "loop"], continue: ["Next time around", "loop"],
  start: ["Function", "exit"], define: ["Definition", ""],
  unsupported: ["Inside a box", ""],
};

const state = {
  result: null,        // the answer for `code`
  code: "",            // the code that the page is showing results for
  answers: {},         // explanations by level, for `code`
  round: 0,            // goes up with each run, so late answers can be ignored
  marked: [],          // editor lines that are highlighted
};

const editor = CodeMirror.fromTextArea($("editor"), {
  mode: "python",
  lineNumbers: true,
  indentUnit: 4,
  extraKeys: {
    Tab: (cm) => cm.somethingSelected() ? cm.indentSelection("add") : cm.execCommand("insertSoftTab"),
    "Shift-Tab": (cm) => cm.indentSelection("subtract"),
    "Ctrl-Enter": () => run(),
    "Cmd-Enter": () => run(),
  },
});

// ---- small helpers ----

// Text always goes in as text, never as HTML, so pasted code cannot add markup.
function make(tag, className, text) {
  const element = document.createElement(tag);
  if (className) element.className = className;
  if (text !== undefined) element.textContent = text;
  return element;
}

// Shows `names in backticks` as code, the way explanations are written.
function withCode(text) {
  return text.split(/`([^`\n]+)`/).map((part, i) => i % 2 ? make("code", "", part) : part);
}

function setStatus(box, ...children) { box.replaceChildren(...children); }

const currentLevel = () => document.querySelector("input[name=level]:checked").value;

async function ask(path, body) {
  let response;
  try {
    response = await fetch(path, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
    });
  } catch {
    throw new Error("The app is not answering. Check that it is still running, then try again.");
  }
  if (response.status === 413) throw new Error("This program is too long.");
  const answer = await response.json().catch(() => null);
  if (!answer) throw new Error("The app sent an answer that could not be read. Try again.");
  return answer;
}

// ---- running ----

async function run() {
  const round = ++state.round;
  clearResults();
  $("run").disabled = true;
  setStatus($("map-status"), make("p", "working", "Drawing the flowchart"));
  const code = editor.getValue();
  try {
    const result = await ask("/api/analyze", { code });
    if (round !== state.round) return;
    setStatus($("map-status"));
    if (!result.ok) return showCodeError(result.error);
    if (result.empty) {
      return showProblem("There is no code to explain yet. Paste some Python, or choose an example.");
    }
    state.result = result;
    state.code = code;
    showWalk();
    showWarnings();
    // The two halves do not wait for each other, and either one may fail alone.
    await Promise.all([showMaps(round), showExplanations(round)]);
  } catch (error) {
    if (round !== state.round) return;
    setStatus($("map-status"));
    showProblem(error.message);
  } finally {
    if (round === state.round) $("run").disabled = false;
  }
}

function clearResults() {
  state.result = null;
  state.answers = {};
  highlight([], []);
  editor.eachLine((line) => { editor.removeLineClass(line, "wrap", "wrong"); });
  for (const id of ["error", "summary", "walk-empty", "map-empty"]) $(id).hidden = true;
  for (const id of ["walk", "walk-status", "map-status", "warnings", "maps"]) $(id).replaceChildren();
  for (const id of ["walk-panel", "map-panel"]) $(id).classList.remove("stale");
}

function showProblem(message) {
  $("error").textContent = message;
  $("error").hidden = false;
  $("walk-empty").hidden = false;
  $("map-empty").hidden = false;
  editor.refresh();
}

function showCodeError({ line, message }) {
  showProblem(`Line ${line}: ${message}.`);
  if (line <= editor.lineCount()) {
    editor.addLineClass(line - 1, "wrap", "wrong");
    editor.scrollIntoView({ line: line - 1, ch: 0 }, 60);
  }
}

// ---- walkthrough ----

const lineRange = ({ line, lastLine }) => lastLine > line ? `${line}–${lastLine}` : `${line}`;

function showWalk() {
  const source = state.code.split("\n");
  const dead = new Set(state.result.graphs.flatMap((graph) => graph.unreachableLines));
  $("walk").replaceChildren(...state.result.lines.map((entry) => {
    const button = make("button");
    button.type = "button";
    button.dataset.line = entry.line;
    const body = make("span");
    const [label, style] = KIND_LABELS[entry.kind] || [];
    if (dead.has(entry.line)) body.append(make("span", "kind dead", "Can never run"));
    else if (label) body.append(make("span", `kind ${style}`, label));
    const text = make("span", "text");
    text.append(make("code", "", source.slice(entry.line - 1, entry.lastLine).join("\n").trim()));
    body.append(text);
    button.append(make("span", "number", lineRange(entry)), body);
    button.addEventListener("click", () => selectLine(entry.line, "walk"));
    const item = make("li");
    item.append(button);
    return item;
  }));
}

async function showExplanations(round) {
  const level = currentLevel();
  let answer = state.answers[level];
  if (!answer) {
    setStatus($("walk-status"), make("p", "working", "Writing the explanations"));
    try {
      answer = await ask("/api/explain", { code: state.code, level });
    } catch (error) {
      answer = { ok: false, message: error.message };
    }
    if (round !== state.round || !state.result) return;
    if (answer.ok) state.answers[level] = answer;
    if (level !== currentLevel()) return;  // the user switched while we waited
  }
  if (!answer.ok) {
    const notice = make("div", "notice", answer.message);
    const retry = make("button", "", "Try again");
    retry.type = "button";
    retry.addEventListener("click", () => showExplanations(state.round));
    notice.append(retry);
    setStatus($("walk-status"), notice);
    $("summary").hidden = true;
    showWalk();  // back to the plain code, so old wording is not left behind
    return;
  }
  const credit = answer.source === "saved"
    ? "These explanations were written in advance for this example."
    : "Written by Claude, an AI, which can make mistakes. The flowchart is worked out from the code.";
  setStatus($("walk-status"), make("p", "credit", credit));
  $("summary").replaceChildren(...withCode(answer.summary));
  $("summary").hidden = !answer.summary;
  for (const button of $("walk").querySelectorAll("button")) {
    button.querySelector(".text").replaceChildren(
      ...withCode(answer.lines[button.dataset.line] || "No explanation came back for this line."));
  }
}

// ---- flowchart ----

if (window.mermaid) {
  mermaid.initialize({
    startOnLoad: false,
    securityLevel: "strict",
    theme: "neutral",
    themeVariables: { fontFamily: '"Segoe UI", system-ui, sans-serif', fontSize: "15px" },
    maxTextSize: 1000000,
    maxEdges: 5000,
    flowchart: { useMaxWidth: false, nodeSpacing: 30, rankSpacing: 36 },
  });
}

async function showMaps(round) {
  const legend = make("p", "legend",
    "Diamonds are decisions. Six-sided boxes are loops. A dotted arrow goes back to repeat.");
  $("maps").replaceChildren(legend);
  for (const [index, graph] of state.result.graphs.entries()) {
    const card = make("article", "map");
    const picture = make("div", "picture");
    card.append(make("h3", "", graph.name), describeGraph(graph), picture);
    $("maps").append(card);
    try {
      if (!window.mermaid) throw new Error("the drawing library did not load");
      const { svg } = await mermaid.render(`drawing-${round}-${index}`, graph.mermaid);
      if (round !== state.round) return;
      picture.innerHTML = svg;  // made by Mermaid in its strict mode from escaped text
      fitPicture(picture);
      connectNodes(picture, graph);
    } catch (error) {
      if (round !== state.round) return;
      console.error(error);
      picture.replaceChildren(make("p", "notice bad",
        "This flowchart could not be drawn. The walkthrough still works."));
    }
  }
}

// Shrinks a wide flowchart to the panel, but never so far that it is hard to read.
// One that is still too wide scrolls, beginning with its Start box in the middle.
const SMALLEST_SCALE = 0.7;

function fitPicture(picture) {
  const svg = picture.querySelector("svg");
  if (!svg) return;
  const { width, height } = svg.viewBox.baseVal;
  const scale = Math.min(1, Math.max(SMALLEST_SCALE, picture.clientWidth / width));
  svg.setAttribute("width", width * scale);
  svg.setAttribute("height", height * scale);
  const start = svg.querySelector("g.node.k-start");
  if (!start) return;
  const middle = (box) => box.left + box.width / 2;
  picture.scrollLeft += middle(start.getBoundingClientRect()) - middle(picture.getBoundingClientRect());
}

window.addEventListener("resize", () => {
  for (const picture of document.querySelectorAll(".picture")) fitPicture(picture);
});

function describeGraph(graph) {
  const facts = make("p", "facts");
  const decisions = graph.complexity - 1;
  const about = graph.approximate ? "about " : "";
  const parts = [
    `Complexity ${about}${graph.complexity} (${decisions} ${decisions === 1 ? "decision" : "decisions"} + 1)`,
  ];
  if (graph.loops) parts.push(graph.loops === 1 ? "1 loop" : `${graph.loops} loops`);
  if (graph.recursive) parts.push("calls itself");
  facts.append(parts.join(" · "));
  if (graph.unreachableLines.length) {
    const dead = make("span", "dead", " · Can never run: ");
    graph.unreachableLines.forEach((line, i) => {
      if (i) dead.append(", ");
      dead.append(lineButton(line));
    });
    facts.append(dead);
  }
  return facts;
}

function lineButton(line) {
  const button = make("button", "", `line ${line}`);
  button.type = "button";
  button.addEventListener("click", () => selectLine(line, "link"));
  return button;
}

function showWarnings() {
  $("warnings").replaceChildren(...state.result.warnings.map(({ line, message }) => {
    const item = make("li");
    item.append(lineButton(line), `: ${message}`);
    return item;
  }));
}

// Mermaid keeps our name for each node, such as "g0n3", in data-id.
function connectNodes(picture, graph) {
  const elements = new Map(
    [...picture.querySelectorAll("g.node")].map((element) => [element.dataset.id, element]));
  for (const node of graph.nodes) {
    const element = elements.get(node.id);
    if (!element) {
      console.error(`The flowchart has no box named ${node.id}, so it cannot be linked.`);
      continue;
    }
    element.dataset.node = node.id;
    if (!node.lines.length) continue;  // Start, End and the meeting points have no code
    element.setAttribute("tabindex", "0");
    element.setAttribute("role", "button");
    element.setAttribute("aria-label", `${node.text}, line ${node.lines[0]}`);
    element.addEventListener("click", () => selectNode(node));
    element.addEventListener("keydown", (event) => {
      if (event.key !== "Enter" && event.key !== " ") return;
      event.preventDefault();
      selectNode(node);
    });
  }
}

// ---- linked highlighting ----

// `from` is where the user clicked. That place is already in view, so only the
// other two scroll.
function selectLine(line, from) {
  if (!state.result) return;
  const entry = state.result.lines.find((l) => l.line <= line && line <= l.lastLine &&
    state.result.nodeOfLine[line] === l.node);
  const nodeId = state.result.nodeOfLine[line];
  if (!nodeId) return highlight([], []);  // a comment or a blank line
  const lines = [];
  for (let n = entry ? entry.line : line; n <= (entry ? entry.lastLine : line); ++n) lines.push(n);
  highlight(lines, [nodeId], from);
}

function selectNode(node) { highlight(node.lines, [node.id], "map"); }

// Scrolls the panels around an element, but not the page, which would jump away
// from what the user clicked when the panels are stacked in a narrow window.
function reveal(element) {
  for (let box = element.parentElement; box; box = box.parentElement) {
    if (!box.matches(".scroll, .picture")) continue;
    const inner = element.getBoundingClientRect();
    const outer = box.getBoundingClientRect();
    const margin = 12;
    if (inner.top < outer.top) box.scrollTop -= outer.top - inner.top + margin;
    else if (inner.bottom > outer.bottom) box.scrollTop += inner.bottom - outer.bottom + margin;
    if (inner.left < outer.left) box.scrollLeft -= outer.left - inner.left + margin;
    else if (inner.right > outer.right) box.scrollLeft += inner.right - outer.right + margin;
  }
}

function highlight(lines, nodeIds, from) {
  for (const line of state.marked) editor.removeLineClass(line, "wrap", "lit");
  state.marked = lines.filter((n) => n <= editor.lineCount())
    .map((n) => editor.addLineClass(n - 1, "wrap", "lit"));
  if (lines.length && from !== "code") {
    editor.scrollIntoView({ from: { line: lines[0] - 1, ch: 0 }, to: { line: lines.at(-1) - 1, ch: 0 } }, 40);
  }

  const wanted = new Set(lines);
  let first = true;
  for (const button of $("walk").querySelectorAll("button")) {
    const lit = wanted.has(Number(button.dataset.line));
    button.classList.toggle("lit", lit);
    button.setAttribute("aria-pressed", String(lit));
    if (lit && first && from !== "walk") reveal(button);
    if (lit) first = false;
  }

  for (const element of $("maps").querySelectorAll("[data-node]")) {
    const lit = nodeIds.includes(element.dataset.node);
    element.classList.toggle("lit", lit);
    if (lit && from !== "map") reveal(element);
  }
}

// ---- events ----

$("run").addEventListener("click", run);

for (const input of document.querySelectorAll("input[name=level]")) {
  input.addEventListener("change", () => { if (state.result) showExplanations(state.round); });
}

// After an edit, the old results no longer match the line numbers.
editor.on("change", () => {
  if (!state.result) return;
  ++state.round;
  state.result = null;
  highlight([], []);
  $("run").disabled = false;
  $("walk-panel").classList.add("stale");
  $("map-panel").classList.add("stale");
  setStatus($("walk-status"));
  setStatus($("map-status"), make("p", "notice", "The code has changed. Press Explain code to update."));
});

editor.on("cursorActivity", () => {
  if (editor.hasFocus()) selectLine(editor.getCursor().line + 1, "code");
});
editor.on("mousedown", (cm, event) => {
  selectLine(cm.coordsChar({ left: event.clientX, top: event.clientY }).line + 1, "code");
});
editor.on("gutterClick", (cm, line) => selectLine(line + 1, "code"));

fetch("/api/examples").then((r) => r.json()).then((examples) => {
  for (const { title } of examples) $("examples").append(new Option(title));
  $("examples").addEventListener("change", (event) => {
    const example = examples[event.target.selectedIndex - 1];
    event.target.selectedIndex = 0;  // so the same example can be chosen again
    if (!example) return;
    editor.setValue(example.code);
    run();
  });
}).catch(() => { $("examples").disabled = true; });
