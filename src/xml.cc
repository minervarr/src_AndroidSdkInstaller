// SPDX-License-Identifier: AGPL-3.0-or-later
#include "android_sdk/xml.hh"

#include <cstdint>
#include <fstream>
#include <sstream>

#include "android_sdk/error.hh"

namespace sdk::xml {
namespace {

constexpr int kMaxDepth = 512;

class Parser {
 public:
  explicit Parser(std::string_view s) : s_(s) {}

  Node document() {
    if (s_.substr(0, 3) == "\xEF\xBB\xBF") pos_ = 3;
    skip_misc();
    if (eof() || s_[pos_] != '<') fail("no root element");
    Node root = element(0);
    skip_misc();
    if (!eof()) fail("junk after the root element");
    return root;
  }

 private:
  std::string_view s_;
  std::size_t pos_ = 0;

  bool eof() const { return pos_ >= s_.size(); }
  [[noreturn]] void fail(const std::string& what) const {
    throw XmlError("xml: " + what + " (at byte " + std::to_string(pos_) + ")");
  }
  bool starts(std::string_view lit) const { return s_.substr(pos_, lit.size()) == lit; }
  void skip_ws() { while (!eof() && is_ws(s_[pos_])) ++pos_; }
  static bool is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
  void skip_past(std::string_view end, const char* what) {
    auto p = s_.find(end, pos_);
    if (p == std::string_view::npos) fail(std::string("unterminated ") + what);
    pos_ = p + end.size();
  }
  // Prolog/epilog: whitespace, comments, processing instructions, DOCTYPE.
  void skip_misc() {
    for (;;) {
      skip_ws();
      if (starts("<?")) skip_past("?>", "processing instruction");
      else if (starts("<!--")) skip_past("-->", "comment");
      else if (starts("<!DOCTYPE")) skip_doctype();
      else return;
    }
  }
  void skip_doctype() {
    int depth = 0;
    while (!eof()) {
      char c = s_[pos_++];
      if (c == '[') ++depth;
      else if (c == ']') --depth;
      else if (c == '>' && depth <= 0) return;
    }
    fail("unterminated DOCTYPE");
  }
  static bool name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
           c == '.' || c == ':' || (static_cast<unsigned char>(c) >= 0x80);
  }
  std::string name() {
    std::size_t b = pos_;
    while (!eof() && name_char(s_[pos_])) ++pos_;
    if (b == pos_) fail("name expected");
    return std::string(s_.substr(b, pos_ - b));
  }
  static void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }
  // Decodes text with entities; pos_ stays at the delimiter.
  std::string decode(std::string_view raw) const {
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
      if (raw[i] != '&') { out += raw[i]; continue; }
      auto semi = raw.find(';', i);
      if (semi == std::string_view::npos) fail("unterminated entity");
      std::string_view ent = raw.substr(i + 1, semi - i - 1);
      if (ent == "lt") out += '<';
      else if (ent == "gt") out += '>';
      else if (ent == "amp") out += '&';
      else if (ent == "quot") out += '"';
      else if (ent == "apos") out += '\'';
      else if (ent.size() > 1 && ent[0] == '#') {
        bool hex = ent[1] == 'x' || ent[1] == 'X';
        std::string num(ent.substr(hex ? 2 : 1));
        if (num.empty()) fail("bad character reference");
        char* endp = nullptr;
        unsigned long cp = std::strtoul(num.c_str(), &endp, hex ? 16 : 10);
        if (*endp != '\0' || cp == 0 || cp > 0x10FFFF) fail("bad character reference");
        append_utf8(out, static_cast<std::uint32_t>(cp));
      } else {
        fail("unknown entity &" + std::string(ent) + ";");
      }
      i = semi;
    }
    return out;
  }

  Node element(int depth) {
    if (depth > kMaxDepth) fail("nesting too deep");
    ++pos_;  // '<'
    Node n;
    n.name = name();
    for (;;) {
      skip_ws();
      if (eof()) fail("unterminated start tag");
      if (s_[pos_] == '>') { ++pos_; break; }
      if (starts("/>")) { pos_ += 2; return n; }
      std::string key = name();
      skip_ws();
      if (eof() || s_[pos_] != '=') fail("'=' expected after attribute name");
      ++pos_;
      skip_ws();
      if (eof() || (s_[pos_] != '"' && s_[pos_] != '\'')) fail("quoted attribute value expected");
      char q = s_[pos_++];
      auto end = s_.find(q, pos_);
      if (end == std::string_view::npos) fail("unterminated attribute value");
      std::string value = decode(s_.substr(pos_, end - pos_));
      pos_ = end + 1;
      for (const auto& a : n.attrs)
        if (a.first == key) fail("duplicate attribute " + key);
      n.attrs.emplace_back(std::move(key), std::move(value));
    }
    bool leading = true;  // still collecting the text before the first child
    for (;;) {
      if (eof()) fail("unterminated element <" + n.name + ">");
      if (s_[pos_] != '<') {
        auto end = s_.find('<', pos_);
        if (end == std::string_view::npos) fail("unterminated element <" + n.name + ">");
        std::string t = decode(s_.substr(pos_, end - pos_));
        pos_ = end;
        if (leading) n.text += t;
      } else if (starts("</")) {
        pos_ += 2;
        std::string close = name();
        skip_ws();
        if (eof() || s_[pos_] != '>') fail("'>' expected in end tag");
        ++pos_;
        if (close != n.name) fail("mismatched tag </" + close + "> for <" + n.name + ">");
        return n;
      } else if (starts("<!--")) {
        skip_past("-->", "comment");
      } else if (starts("<![CDATA[")) {
        pos_ += 9;
        auto end = s_.find("]]>", pos_);
        if (end == std::string_view::npos) fail("unterminated CDATA");
        if (leading) n.text += std::string(s_.substr(pos_, end - pos_));
        pos_ = end + 3;
      } else if (starts("<?")) {
        skip_past("?>", "processing instruction");
      } else {
        leading = false;
        n.children.push_back(element(depth + 1));
      }
    }
  }
};

}  // namespace

std::optional<std::string> Node::attr(std::string_view key) const {
  for (const auto& a : attrs)
    if (a.first == key) return a.second;
  return std::nullopt;
}

std::vector<const Node*> Node::find_all(std::string_view path) const {
  std::vector<const Node*> cur{this};
  std::size_t pos = 0;
  while (pos <= path.size() && !cur.empty()) {
    std::size_t end = path.find('/', pos);
    if (end == std::string_view::npos) end = path.size();
    std::string_view tag = path.substr(pos, end - pos);
    std::vector<const Node*> next;
    for (const Node* n : cur)
      for (const Node& c : n->children)
        if (c.name == tag) next.push_back(&c);
    cur = std::move(next);
    pos = end + 1;
  }
  return cur;
}

const Node* Node::find(std::string_view path) const {
  auto all = find_all(path);
  return all.empty() ? nullptr : all.front();
}

std::optional<std::string> Node::find_text(std::string_view path) const {
  const Node* n = find(path);
  if (!n) return std::nullopt;
  return n->text;
}

Node parse(std::string_view document) { return Parser(document).document(); }

Node parse_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw XmlError("xml: cannot read " + path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return parse(ss.str());
}

}  // namespace sdk::xml
