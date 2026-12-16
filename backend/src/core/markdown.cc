#include "core/markdown.h"

#include <cctype>
#include <vector>

namespace thelife::markdown {

namespace {

bool alnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }
bool space(char c) { return c == ' ' || c == '\t'; }

std::string_view ltrim(std::string_view s) {
  while (!s.empty() && space(s.front())) s.remove_prefix(1);
  return s;
}
std::string_view trim(std::string_view s) {
  s = ltrim(s);
  while (!s.empty() && (space(s.back()) || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

struct Renderer {
  bool html;

  void text(std::string& out, std::string_view s) const {
    if (!html) {
      out += s;
      return;
    }
    for (const char c : s) {
      switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        default: out += c;
      }
    }
  }

  void attr(std::string& out, std::string_view s) const {
    for (const char c : s) {
      if (c == '"') out += "&quot;";
      else text(out, std::string_view(&c, 1));
    }
  }

  // Closing delimiter `d` for an opener at `from`: not preceded by a space, inner text non-empty. For "_" and "__"
  // the closer must also end a word (snake_case stays literal); a single "*" / "_" closer must not be doubled.
  static size_t closer(std::string_view s, size_t from, std::string_view d) {
    for (size_t j = from; j + d.size() <= s.size(); ++j) {
      if (s[j] == '\n' && j + 1 < s.size() && s[j + 1] == '\n') return std::string_view::npos;  // not across paragraphs
      if (s.compare(j, d.size(), d) != 0) continue;
      if (j == from || space(s[j - 1])) continue;
      const size_t after = j + d.size();
      if (d.size() == 1 && after < s.size() && s[after] == d[0]) {
        ++j;  // part of a "**" run: skip it whole
        continue;
      }
      if (d[0] == '_' && after < s.size() && alnum(s[after])) continue;
      // "***" closing "**...*...": the last two close the bold, the first one the inner italic.
      while (d.size() == 2 && j + 2 < s.size() && s[j + 2] == d[0]) ++j;
      return j;
    }
    return std::string_view::npos;
  }

  // Inline spans. inCode=false where Telegram forbids code entities (inside bold, italic, strike or a link).
  void inl(std::string& out, std::string_view s, bool codeAllowed, int depth = 0) const {
    size_t i = 0;
    std::string_view pending;  // literal run, flushed before any markup
    auto lit = [&](size_t n) { pending = std::string_view(s.data() + i - pending.size(), pending.size() + n); i += n; };
    auto flush = [&] {
      text(out, pending);
      pending = {};
    };
    auto wrap = [&](const char* tag, std::string_view inner) {
      if (html) out += std::string("<") + tag + ">";
      inl(out, inner, false, depth + 1);
      if (html) out += std::string("</") + tag + ">";
    };
    while (i < s.size()) {
      const char c = s[i];
      // Backslash escapes: "\*" is a literal asterisk.
      if (c == '\\' && i + 1 < s.size() && std::ispunct(static_cast<unsigned char>(s[i + 1]))) {
        flush();
        text(out, s.substr(i + 1, 1));
        i += 2;
        continue;
      }
      if (c == '`') {
        size_t k = 0;
        while (i + k < s.size() && s[i + k] == '`') ++k;
        const std::string ticks(k, '`');
        size_t end = s.find(ticks, i + k);
        while (end != std::string_view::npos && end + k < s.size() && s[end + k] == '`') end = s.find(ticks, end + k + 1);
        if (end == std::string_view::npos) {
          lit(k);
          continue;
        }
        flush();
        auto code = s.substr(i + k, end - i - k);
        if (code.size() >= 2 && code.front() == ' ' && code.back() == ' ') code = code.substr(1, code.size() - 2);
        if (html && codeAllowed) out += "<code>";
        text(out, code);
        if (html && codeAllowed) out += "</code>";
        i = end + k;
        continue;
      }
      if (depth < 8 && (c == '*' || c == '_' || c == '~') && i + 1 < s.size() && s[i + 1] == c &&
          i + 2 < s.size() && !space(s[i + 2]) && (c != '_' || i == 0 || !alnum(s[i - 1]))) {
        const std::string d(2, c);
        if (const auto j = closer(s, i + 2, d); j != std::string_view::npos) {
          flush();
          wrap(c == '~' ? "s" : "b", s.substr(i + 2, j - i - 2));
          i = j + 2;
          continue;
        }
      }
      if (depth < 8 && (c == '*' || c == '_') && i + 1 < s.size() && !space(s[i + 1]) && s[i + 1] != c &&
          (c != '_' || i == 0 || !alnum(s[i - 1]))) {
        if (const auto j = closer(s, i + 1, std::string_view(&s[i], 1)); j != std::string_view::npos) {
          flush();
          wrap("i", s.substr(i + 1, j - i - 1));
          i = j + 1;
          continue;
        }
      }
      if (c == '[') {
        const auto close = s.find(']', i + 1);
        const auto nl = s.find('\n', i + 1);
        if (close != std::string_view::npos && (nl == std::string_view::npos || close < nl) && close + 1 < s.size() &&
            s[close + 1] == '(') {
          size_t rp = std::string_view::npos;  // the matching ")", parentheses inside a URL balanced
          for (size_t k = close + 2, open = 1; k < s.size() && s[k] != '\n'; ++k) {
            if (s[k] == '(') ++open;
            else if (s[k] == ')' && --open == 0) {
              rp = k;
              break;
            }
          }
          if (rp != std::string_view::npos) {
            auto target = trim(s.substr(close + 2, rp - close - 2));
            if (const auto sp = target.find(' '); sp != std::string_view::npos) target = target.substr(0, sp);  // title
            const auto label = s.substr(i + 1, close - i - 1);
            const bool web = target.rfind("http://", 0) == 0 || target.rfind("https://", 0) == 0;
            flush();
            if (web && html) {
              out += "<a href=\"";
              attr(out, target);
              out += "\">";
              inl(out, label, false, depth + 1);
              out += "</a>";
            } else {
              inl(out, label, false, depth + 1);
              if (web && label != target) {
                out += " (";
                text(out, target);
                out += ")";
              }
            }
            i = rp + 1;
            continue;
          }
        }
      }
      lit(1);
    }
    flush();
  }

  static bool isRule(std::string_view t) {
    if (t.size() < 3 || (t[0] != '-' && t[0] != '*' && t[0] != '_')) return false;
    int n = 0;
    for (const char c : t) {
      if (c == t[0]) ++n;
      else if (!space(c)) return false;
    }
    return n >= 3;
  }

  static bool isTableSeparator(std::string_view t) {
    bool dash = false;
    for (const char c : t) {
      if (c == '-') dash = true;
      else if (c != '|' && c != ':' && !space(c)) return false;
    }
    return dash;
  }

  static std::vector<std::string_view> cells(std::string_view row) {
    row = trim(row);
    if (!row.empty() && row.front() == '|') row.remove_prefix(1);
    if (!row.empty() && row.back() == '|') row.remove_suffix(1);
    std::vector<std::string_view> out;
    size_t start = 0;
    for (size_t i = 0; i <= row.size(); ++i) {
      if (i == row.size() || (row[i] == '|' && (i == 0 || row[i - 1] != '\\'))) {
        out.push_back(trim(row.substr(start, i - start)));
        start = i + 1;
      }
    }
    return out;
  }

  // Bold line (headings, table headers): code spans inside it are shown as plain text.
  void boldLine(std::string& out, std::string_view s) const {
    if (html) out += "<b>";
    inl(out, s, false);
    if (html) out += "</b>";
  }

  std::string render(std::string_view md) const {
    std::vector<std::string_view> lines;
    for (size_t start = 0;;) {
      const auto nl = md.find('\n', start);
      auto line = md.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
      if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
      lines.push_back(line);
      if (nl == std::string_view::npos) break;
      start = nl + 1;
    }
    std::string out;
    out.reserve(md.size() + md.size() / 4);
    bool first = true;
    for (size_t i = 0; i < lines.size();) {
      if (!first) out += '\n';
      first = false;
      const auto line = lines[i];
      const auto t = ltrim(line);
      if (trim(t).empty()) {  // blank line: kept as a paragraph break
        ++i;
        continue;
      }

      // Fenced code: everything literal until the closing fence (or the end).
      if (t.rfind("```", 0) == 0 || t.rfind("~~~", 0) == 0) {
        const auto fence = t.substr(0, 3);
        std::string lang;
        for (const char c : trim(t.substr(3))) {
          if (alnum(c) || c == '+' || c == '-' || c == '_' || c == '#') lang += c;
          else break;
        }
        std::string code;
        size_t j = i + 1;
        for (; j < lines.size() && ltrim(lines[j]).rfind(fence, 0) != 0; ++j) {
          if (j > i + 1) code += '\n';
          code += lines[j];
        }
        if (html) out += lang.empty() ? "<pre>" : "<pre><code class=\"language-" + lang + "\">";
        text(out, code);
        if (html) out += lang.empty() ? "</pre>" : "</code></pre>";
        i = j < lines.size() ? j + 1 : j;
        continue;
      }
      // Headings.
      if (!t.empty() && t[0] == '#') {
        size_t h = 0;
        while (h < t.size() && t[h] == '#') ++h;
        if (h <= 6 && (h == t.size() || space(t[h]))) {
          auto title = trim(t.substr(h));
          while (!title.empty() && title.back() == '#') title.remove_suffix(1);  // closing hashes
          boldLine(out, trim(title));
          ++i;
          continue;
        }
      }
      if (isRule(t)) {
        out += "──────────";
        ++i;
        continue;
      }
      // Tables: header row bold, separator dropped, cells joined by " | ".
      if (!t.empty() && t[0] == '|' && i + 1 < lines.size() && isTableSeparator(trim(lines[i + 1]))) {
        size_t j = i;
        bool head = true;
        for (; j < lines.size() && !ltrim(lines[j]).empty() && ltrim(lines[j])[0] == '|'; ++j) {
          if (j == i + 1) continue;  // the separator
          if (j > i) out += '\n';
          std::string row;
          bool firstCell = true;
          for (const auto cell : cells(lines[j])) {
            if (!firstCell) row += " | ";
            firstCell = false;
            row += cell;
          }
          if (head) boldLine(out, row);
          else inl(out, row, true);
          head = false;
        }
        i = j;
        continue;
      }
      // Block quotes: consecutive "> " lines, one level (Telegram cannot nest them).
      if (!t.empty() && t[0] == '>') {
        size_t j = i;
        if (html) out += "<blockquote>";
        for (; j < lines.size() && !ltrim(lines[j]).empty() && ltrim(lines[j])[0] == '>'; ++j) {
          if (j > i) out += '\n';
          auto q = ltrim(lines[j]);
          while (!q.empty() && (q[0] == '>' || space(q[0]))) q.remove_prefix(1);
          inl(out, q, true);
        }
        if (html) out += "</blockquote>";
        i = j;
        continue;
      }
      // List items: "- x", "* x", "+ x" (task boxes "[ ]" / "[x]" too); numbered items stay as written.
      if (t.size() >= 2 && (t[0] == '-' || t[0] == '*' || t[0] == '+') && space(t[1])) {
        const auto indent = line.size() - t.size();
        out.append(indent / 2 * 2, ' ');
        auto item = ltrim(t.substr(2));
        if (item.rfind("[ ] ", 0) == 0) {
          out += "☐ ";
          item.remove_prefix(4);
        } else if (item.rfind("[x] ", 0) == 0 || item.rfind("[X] ", 0) == 0) {
          out += "☑ ";
          item.remove_prefix(4);
        } else {
          out += "• ";
        }
        inl(out, item, true);
        ++i;
        continue;
      }
      // Paragraph text: a run of lines up to a blank line or a block, so a span may wrap a line.
      size_t j = i + 1;
      while (j < lines.size() && !trim(lines[j]).empty()) {
        const auto n = ltrim(lines[j]);
        if (n[0] == '#' || n[0] == '>' || n[0] == '|' || n.rfind("```", 0) == 0 || n.rfind("~~~", 0) == 0 ||
            isRule(n) || (n.size() >= 2 && (n[0] == '-' || n[0] == '*' || n[0] == '+') && space(n[1])))
          break;
        ++j;
      }
      const auto from = static_cast<size_t>(lines[i].data() - md.data());
      const auto to = static_cast<size_t>(lines[j - 1].data() - md.data()) + lines[j - 1].size();
      std::string para(md.substr(from, to - from));
      std::erase(para, '\r');
      inl(out, para, true);
      i = j;
    }
    return out;
  }
};

}  // namespace

std::string toTelegramHtml(std::string_view md) { return Renderer{true}.render(md); }
std::string toPlainText(std::string_view md) { return Renderer{false}.render(md); }

}  // namespace thelife::markdown
