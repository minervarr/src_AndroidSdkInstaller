// SPDX-License-Identifier: AGPL-3.0-or-later
// Minimal XML reader (elements, attributes, text, entities, CDATA). No namespaces, no DTD processing: element
// names keep their prefix as written. Enough for Google's repository2-3.xml; behaves like the subset of
// xml.etree.ElementTree the Python core used (find/findall by plain tag path, findtext, get).
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sdk::xml {

struct Node {
  std::string name;
  std::vector<std::pair<std::string, std::string>> attrs;
  std::string text;                 // text before the first child element (ElementTree .text; "" if none)
  std::vector<Node> children;

  std::optional<std::string> attr(std::string_view key) const;
  // Path of tags separated by '/', e.g. "archives/archive". First match in document order.
  const Node* find(std::string_view path) const;
  std::vector<const Node*> find_all(std::string_view path) const;
  // ElementTree findtext: text of the first match ("" when empty), nullopt when there is no match.
  std::optional<std::string> find_text(std::string_view path) const;
};

// Throws XmlError (with a byte offset) on malformed input.
Node parse(std::string_view document);
Node parse_file(const std::string& path);

}  // namespace sdk::xml
