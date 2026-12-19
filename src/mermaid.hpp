// Writes a control-flow graph as Mermaid text, which the page turns into a
// picture. The diagram comes only from the graph. No AI is involved.
#pragma once

#include "analysis.hpp"
#include "cfg.hpp"

#include <string>
#include <string_view>

namespace ce {

// The name of a node in the diagram and in the page, such as "g0n3".
std::string nodeId(NodeRef ref);

// Makes any source text safe inside a quoted Mermaid label.
std::string escapeLabel(std::string_view text);

std::string toMermaid(const Graph& graph, const Analysis& analysis, int graphIndex);

std::string_view kindName(NodeKind kind);

} // namespace ce
