# Who did what

## Benjamin Ruffin

- Set what the app must do. The detailed task, with the tests that had to pass, came
  from another Claude session that Benjamin started.
- Gave the course's requirements.
- Chose C++ instead of Python for the app, and CLion as the place to build it.

### My own work

<!-- Benjamin: this part is yours. Only write what you did yourself, and delete this
     note when you are done. For example: what you changed, tested or fixed, with the
     commit, and the part you can explain best. -->

*Nothing has been added here yet.*

## Claude (an AI assistant made by Anthropic)

Claude wrote all of the following on 2026-12-18, from Benjamin's requirements:

- the plan in `docs/initial-plan.md`;
- all the C++ code in `src/`, the page in `web/`, and the tools in `tools/`;
- all the tests and sample programs;
- the saved explanations in `data/examples/`;
- the documentation, including this file.

Claude also ran the tests and the browser checks, and fixed the problems they found.

The commits carry Benjamin's name because they were made on Benjamin's computer. They
are not a claim that Benjamin typed the code.

When the app explains code that is not one of the examples, Claude writes those
explanations too, through the API.

## Libraries written by others

cpp-httplib, nlohmann/json, doctest, CodeMirror and Mermaid. See
[third_party/README.md](third_party/README.md). None of them build the syntax tree,
the graph or the analysis. Those are this project's own code.
