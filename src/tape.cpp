// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "tape.hpp"

#include "date.hpp"
#include "suggest.hpp"
#include "text.hpp"
#include "units.hpp"

#include <functional>
#include <map>
#include <sstream>

namespace lc {

namespace {

bool builtin_name(const std::string& name) {
  if (known_unit(name) || known_ingredient(name) || month_from_name(name) != 0) return true;
  const std::string s = lower_ascii(name);
  static const char* kWords[] = {
      "ans", "pi", "e", "phi", "today", "tomorrow", "yesterday",
      "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh",
      "ln", "log", "log10", "log2", "exp", "sqrt", "cbrt", "abs", "floor", "ceil", "round",
      "fact", "factorial", "gcd", "lcm", "min", "max", "pow", "mod", "not", "and", "or",
      "xor", "shl", "shr", "of", "in", "to", "sum", "average", "total", "above", nullptr};
  for (int i = 0; kWords[i]; ++i) {
    if (s == kWords[i]) return true;
  }
  return false;
}

void walk_refs(const Node* node, TapeLine& line) {
  if (!node) return;
  if (node->kind == Node::Kind::Ident) {
    if (ieq(node->text, "ans") || node->text == "_") line.uses_ans = true;
    else if (!builtin_name(node->text)) line.refs.push_back(node->text);
  } else if (node->kind == Node::Kind::Assign) {
    line.defined = node->text;
  } else if (node->kind == Node::Kind::Aggregate) {
    line.uses_section = true;
  }
  for (const auto& kid : node->kids) walk_refs(kid.get(), line);
}

struct Prepared {
  LineKind kind = LineKind::Expr;
  std::string code;
  int lead = 0;
};

Prepared prepare_line(const std::string& input) {
  Prepared prep;
  const std::string trimmed = trim_copy(input);
  if (trimmed.empty()) {
    prep.kind = LineKind::Blank;
    return prep;
  }
  if (trimmed[0] == '#') {
    prep.kind = LineKind::Heading;
    return prep;
  }
  if (trimmed.size() >= 2 && trimmed[0] == '/' && trimmed[1] == '/') {
    prep.kind = LineKind::Comment;
    return prep;
  }
  const std::string stripped = strip_line_comment(input);
  int lead = 0;
  while (lead < static_cast<int>(stripped.size()) &&
         std::isspace(static_cast<unsigned char>(stripped[static_cast<std::size_t>(lead)]))) {
    ++lead;
  }
  int end = static_cast<int>(stripped.size());
  while (end > lead && std::isspace(static_cast<unsigned char>(stripped[static_cast<std::size_t>(end - 1)]))) {
    --end;
  }
  if (lead >= end) {
    prep.kind = LineKind::Comment;
    return prep;
  }
  prep.kind = LineKind::Expr;
  prep.lead = lead;
  prep.code = stripped.substr(static_cast<std::size_t>(lead), static_cast<std::size_t>(end - lead));
  return prep;
}

bool stopped(const Options& opt) {
  return opt.cancel && opt.cancel->load(std::memory_order_relaxed);
}

Options options_for_line(const TapeLine& line, const Options& opt) {
  Options out = opt;
  int base = line.input_base;
  if (base != 2 && base != 8 && base != 10 && base != 16) base = 10;
  out.input_base = base;
  out.programmer = line.programmer;
  out.bare_hex = line.programmer && base == 16;
  return out;
}

void apply_output(TapeLine& line, const EvalOutput& out, int lead) {
  line.result = out.value;
  line.error_begin = -1;
  line.error_end = -1;
  line.suggestion = out.suggestion;
  if (out.cancelled) return;
  if (!out.value.ok()) {
    line.error = out.value.error().empty() ? "Can't evaluate that" : out.value.error();
    if (out.error_begin >= 0) {
      line.error_begin = out.error_begin + lead;
      line.error_end = out.error_end + lead;
    }
    return;
  }
  line.error.clear();
}

}  // namespace

bool magic_tape_line(const std::string& trimmed) {
  return trimmed == "# lunduke-calculator tape 1" || trimmed == "# lunduke-calculator tape 2";
}

void Tape::clear() {
  lines.clear();
  env = Environment{};
  deps_.clear();
  rev_.clear();
  last_eval_count = 0;
}

void Tape::add_line(const std::string& input) {
  TapeLine line;
  line.input = input;
  lines.push_back(std::move(line));
}

void Tape::set_line(int index, const std::string& input) {
  if (index < 0 || index >= static_cast<int>(lines.size())) return;
  TapeLine& line = lines[static_cast<std::size_t>(index)];
  line.input = input;
  line.analyzed = false;
}

void Tape::remove_line(int index) {
  if (index < 0 || index >= static_cast<int>(lines.size())) return;
  lines.erase(lines.begin() + index);
}

void Tape::analyze_line(int index, const Options& opt) {
  TapeLine& line = lines[static_cast<std::size_t>(index)];
  const Prepared prep = prepare_line(line.input);
  line.kind = prep.kind;
  line.defined.clear();
  line.refs.clear();
  line.uses_ans = false;
  line.uses_section = false;
  line.in_cycle = false;
  line.analyzed = true;
  if (prep.kind != LineKind::Expr) return;
  ParseOutput parsed = parse_expression(prep.code, options_for_line(line, opt).input_base, true);
  if (!parsed.root) return;
  walk_refs(parsed.root.get(), line);
}

void Tape::rebuild_graph() {
  const int n = static_cast<int>(lines.size());
  deps_.assign(static_cast<std::size_t>(n), {});
  std::map<std::string, std::vector<int>> defs;
  for (int i = 0; i < n; ++i) {
    const std::string& name = lines[static_cast<std::size_t>(i)].defined;
    if (!name.empty()) defs[name].push_back(i);
  }
  std::vector<int> section;
  int prev = -1;
  for (int i = 0; i < n; ++i) {
    TapeLine& line = lines[static_cast<std::size_t>(i)];
    line.in_cycle = false;
    if (line.kind == LineKind::Heading || line.kind == LineKind::Blank) {
      section.clear();
      continue;
    }
    if (line.kind != LineKind::Expr) continue;
    if (line.uses_ans && prev >= 0) deps_[static_cast<std::size_t>(i)].push_back(prev);
    if (line.uses_section) {
      for (int s : section) deps_[static_cast<std::size_t>(i)].push_back(s);
    }
    for (const std::string& ref : line.refs) {
      const auto it = defs.find(ref);
      if (it == defs.end()) continue;
      int chosen = -1;
      bool mentions_self = false;
      for (int d : it->second) {
        if (d < i) chosen = d;
        if (d == i) mentions_self = true;
      }
      if (chosen < 0) {
        for (int d : it->second) {
          if (d > i) {
            chosen = d;
            break;
          }
        }
      }
      if (chosen < 0 && mentions_self) line.in_cycle = true;
      else if (chosen >= 0) deps_[static_cast<std::size_t>(i)].push_back(chosen);
    }
    if (!line.uses_section) section.push_back(i);
    prev = i;
  }

  std::vector<int> color(static_cast<std::size_t>(n), 0);
  std::vector<int> stack;
  std::function<void(int)> dfs = [&](int u) {
    color[static_cast<std::size_t>(u)] = 1;
    stack.push_back(u);
    for (int v : deps_[static_cast<std::size_t>(u)]) {
      if (v < 0 || v >= n) continue;
      if (color[static_cast<std::size_t>(v)] == 1) {
        bool on = false;
        for (int x : stack) {
          if (x == v) on = true;
          if (on) lines[static_cast<std::size_t>(x)].in_cycle = true;
        }
        lines[static_cast<std::size_t>(u)].in_cycle = true;
      } else if (color[static_cast<std::size_t>(v)] == 0) {
        dfs(v);
      }
    }
    stack.pop_back();
    color[static_cast<std::size_t>(u)] = 2;
  };
  for (int i = 0; i < n; ++i) {
    if (color[static_cast<std::size_t>(i)] == 0) dfs(i);
  }

  rev_.assign(static_cast<std::size_t>(n), {});
  for (int i = 0; i < n; ++i) {
    for (int v : deps_[static_cast<std::size_t>(i)]) {
      if (v >= 0 && v < n) rev_[static_cast<std::size_t>(v)].push_back(i);
    }
  }
}

void Tape::eval_dirty(const Engine& engine, const Options& opt, const std::vector<char>& dirty) {
  env = Environment{};
  std::vector<Value> section;
  last_eval_count = 0;
  const int n = static_cast<int>(lines.size());
  for (int i = 0; i < n; ++i) {
    if (stopped(opt)) return;
    TapeLine& line = lines[static_cast<std::size_t>(i)];
    if (line.kind == LineKind::Heading || line.kind == LineKind::Blank) {
      section.clear();
      line.error.clear();
      line.result = Value();
      line.suggestion.clear();
      continue;
    }
    if (line.kind == LineKind::Comment) {
      line.error.clear();
      line.result = Value();
      line.suggestion.clear();
      continue;
    }
    if (line.in_cycle) {
      line.result = Value::error("This name refers to itself in a cycle");
      line.error = line.result.error();
      line.suggestion.clear();
      continue;
    }
    const bool live = i < static_cast<int>(dirty.size()) && dirty[static_cast<std::size_t>(i)];
    if (!live) {
      if (line.error.empty() && line.result.ok()) {
        if (!line.defined.empty()) env.vars[line.defined] = line.result;
        env.ans = line.result;
        env.has_ans = true;
        if (!line.uses_section) section.push_back(line.result);
      }
      continue;
    }
    const Prepared prep = prepare_line(line.input);
    env.above = section;
    ++last_eval_count;
    EvalOutput out = engine.evaluate(prep.code, env, options_for_line(line, opt));
    if (out.cancelled || stopped(opt)) return;
    apply_output(line, out, prep.lead);
    if (!line.error.empty() || !line.result.ok()) continue;
    env.ans = line.result;
    env.has_ans = true;
    if (!line.uses_section) section.push_back(line.result);
  }
  env.above = section;
}

void Tape::recalculate(const Engine& engine, const Options& opt) {
  const int n = static_cast<int>(lines.size());
  for (int i = 0; i < n; ++i) analyze_line(i, opt);
  rebuild_graph();
  std::vector<char> dirty(static_cast<std::size_t>(n), 1);
  eval_dirty(engine, opt, dirty);
}

void Tape::recalculate_from(const Engine& engine, const Options& opt, int index) {
  const int n = static_cast<int>(lines.size());
  if (n == 0) {
    env = Environment{};
    last_eval_count = 0;
    return;
  }
  std::string old_defined;
  LineKind old_kind = LineKind::Expr;
  bool had = false;
  if (index >= 0 && index < n && lines[static_cast<std::size_t>(index)].analyzed) {
    had = true;
    old_defined = lines[static_cast<std::size_t>(index)].defined;
    old_kind = lines[static_cast<std::size_t>(index)].kind;
  }
  for (int i = 0; i < n; ++i) {
    if (!lines[static_cast<std::size_t>(i)].analyzed) analyze_line(i, opt);
  }
  if (index >= 0 && index < n) analyze_line(index, opt);
  const TapeLine& edited = index >= 0 && index < n ? lines[static_cast<std::size_t>(index)] : lines[0];
  const bool structural = had && (old_kind != edited.kind || old_defined != edited.defined);
  rebuild_graph();

  std::vector<char> dirty(static_cast<std::size_t>(n), 0);
  auto mark = [&](int start) {
    std::vector<int> stack;
    if (start >= 0 && start < n) stack.push_back(start);
    while (!stack.empty()) {
      const int u = stack.back();
      stack.pop_back();
      if (u < 0 || u >= n || dirty[static_cast<std::size_t>(u)]) continue;
      dirty[static_cast<std::size_t>(u)] = 1;
      for (int v : rev_[static_cast<std::size_t>(u)]) stack.push_back(v);
    }
  };
  if (index < 0 || index >= n) {
    dirty.assign(static_cast<std::size_t>(n), 1);
  } else {
    mark(index);
    if (structural || old_defined != edited.defined) {
      for (int j = 0; j < n; ++j) {
        const TapeLine& line = lines[static_cast<std::size_t>(j)];
        for (const std::string& ref : line.refs) {
          if ((!old_defined.empty() && ref == old_defined) ||
              (!edited.defined.empty() && ref == edited.defined && edited.defined != old_defined)) {
            mark(j);
          }
        }
        if (structural && j > index && (line.uses_ans || line.uses_section)) mark(j);
      }
    }
  }
  eval_dirty(engine, opt, dirty);
}

Environment Tape::environment_before(int index) const {
  Environment out;
  std::vector<Value> section;
  const int n = std::min(index, static_cast<int>(lines.size()));
  for (int i = 0; i < n; ++i) {
    const TapeLine& line = lines[static_cast<std::size_t>(i)];
    if (line.kind == LineKind::Heading || line.kind == LineKind::Blank) {
      section.clear();
      continue;
    }
    if (line.kind != LineKind::Expr || line.in_cycle) continue;
    if (!line.error.empty() || !line.result.ok()) continue;
    if (!line.defined.empty()) out.vars[line.defined] = line.result;
    out.ans = line.result;
    out.has_ans = true;
    if (!line.uses_section) section.push_back(line.result);
  }
  out.above = std::move(section);
  return out;
}

std::string Tape::serialize() const {
  std::ostringstream os;
  os << "# lunduke-calculator tape 1\n";
  for (const TapeLine& line : lines) {
    os << line.input << "\n";
  }
  return os.str();
}

void Tape::deserialize(const std::string& text) {
  lines.clear();
  env = Environment{};
  std::istringstream in(text);
  std::string line;
  bool first = true;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (first) {
      first = false;
      if (magic_tape_line(trim_copy(line))) continue;
    }
    add_line(line);
  }
}

}  // namespace lc
