// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "pretty.hpp"

#include "date.hpp"

#include <gdkmm/rgba.h>
#include <pangomm/fontdescription.h>

#include <algorithm>
#include <cmath>

namespace lc {

namespace {

struct Box {
  double w = 0;
  double h = 0;
  double base = 0;
  std::string text;
  int kind = 0;  // 0 text, 1 row, 2 frac, 3 sup, 4 sqrt, 5 gap
  double gap = 0;
  std::vector<Box> ch;
};

int precedence(const Node* n) {
  if (!n) return 10;
  if (n->kind == Node::Kind::Binary) {
    if (n->text == "and" || n->text == "or" || n->text == "xor" || n->text == "shl" || n->text == "shr") {
      return 0;
    }
    if (n->text == "+" || n->text == "-") return 1;
    if (n->text == "*" || n->text == "of" || n->text == "mod") return 2;
    if (n->text == "/") return 2;
    if (n->text == "^") return 4;
  }
  if (n->kind == Node::Kind::Unary) return 3;
  return 10;
}

Box text_box(const Glib::RefPtr<Pango::Layout>& layout, const std::string& text, double px) {
  Pango::FontDescription font("DejaVu Sans");
  font.set_size(static_cast<int>(px * PANGO_SCALE));
  layout->set_font_description(font);
  layout->set_text(text);
  int tw = 0;
  int th = 0;
  layout->get_pixel_size(tw, th);
  Box b;
  b.kind = 0;
  b.text = text;
  b.w = std::max(1, tw);
  b.h = std::max(1, th);
  b.base = layout->get_baseline() / static_cast<double>(PANGO_SCALE);
  b.gap = px;
  return b;
}

Box row_of(std::vector<Box> parts) {
  Box b;
  b.kind = 1;
  b.ch = std::move(parts);
  for (const Box& c : b.ch) {
    b.w += c.w;
    b.base = std::max(b.base, c.base);
  }
  for (const Box& c : b.ch) {
    const double top = b.base - c.base;
    b.h = std::max(b.h, top + c.h);
  }
  if (b.h < 1) b.h = 1;
  return b;
}

Box frac_of(Box num, Box den) {
  Box b;
  b.kind = 2;
  b.w = std::max(num.w, den.w) + 10;
  b.h = num.h + den.h + 7;
  b.base = num.h + 4;
  b.ch.push_back(std::move(num));
  b.ch.push_back(std::move(den));
  return b;
}

Box sup_of(Box base, Box exp) {
  Box b;
  b.kind = 3;
  b.ch.push_back(std::move(base));
  b.ch.push_back(std::move(exp));
  const Box& bb = b.ch[0];
  const Box& ee = b.ch[1];
  b.w = bb.w + ee.w + 1;
  const double raise = std::max(4.0, bb.h * 0.45);
  b.h = std::max(bb.h, ee.h + raise);
  b.base = b.h - (bb.h - bb.base);
  return b;
}

Box sqrt_of(Box inner) {
  Box b;
  b.kind = 4;
  b.ch.push_back(std::move(inner));
  b.w = b.ch[0].w + 16;
  b.h = b.ch[0].h + 6;
  b.base = b.ch[0].base + 4;
  return b;
}

Box paren(const Glib::RefPtr<Pango::Layout>& layout, Box inner, double px) {
  return row_of({text_box(layout, "(", px), std::move(inner), text_box(layout, ")", px)});
}

Box layout_node(const Glib::RefPtr<Pango::Layout>& layout, const Node* n, double px, int parent_prec);

Box maybe_paren(const Glib::RefPtr<Pango::Layout>& layout, const Node* n, double px, int parent_prec,
                bool paren_equal = false) {
  Box inner = layout_node(layout, n, px, parent_prec);
  if (!n) return inner;
  const int child = precedence(n);
  if (child < parent_prec || (paren_equal && child <= parent_prec && child < 10)) {
    return paren(layout, std::move(inner), px);
  }
  return inner;
}

Box layout_unit_symbol(const Glib::RefPtr<Pango::Layout>& layout, const UNode& u, double px) {
  if (u.type == UNode::Type::Div && u.kids.size() == 2 &&
      u.kids[0].type == UNode::Type::Atom && u.kids[1].type == UNode::Type::Atom) {
    return frac_of(text_box(layout, u.kids[0].symbol, px * 0.92),
                   text_box(layout, u.kids[1].symbol, px * 0.92));
  }
  return text_box(layout, u.symbol.empty() ? std::string("?") : u.symbol, px);
}

Box layout_node(const Glib::RefPtr<Pango::Layout>& layout, const Node* n, double px, int parent_prec) {
  if (!n) return text_box(layout, "", px);
  switch (n->kind) {
    case Node::Kind::Number:
      return text_box(layout, n->text.empty() ? std::string("0") : n->text, px);
    case Node::Kind::Ident:
      return text_box(layout, n->text, px);
    case Node::Kind::Date: {
      if (n->today || n->tomorrow || n->yesterday) return text_box(layout, n->text, px);
      if (n->year > 0) {
        return text_box(layout,
                        std::string(month_abbrev(n->month)) + " " + std::to_string(n->day) + ", " +
                            std::to_string(n->year),
                        px);
      }
      return text_box(layout, std::string(month_abbrev(n->month)) + " " + std::to_string(n->day), px);
    }
    case Node::Kind::Unary: {
      if (n->kids.empty()) return text_box(layout, n->text, px);
      if (n->text == "%") {
        return row_of({maybe_paren(layout, n->kids[0].get(), px, 3), text_box(layout, "%", px)});
      }
      if (n->text == "!") {
        return row_of({maybe_paren(layout, n->kids[0].get(), px, 3), text_box(layout, "!", px)});
      }
      const char* op = n->text == "-" ? "−" : n->text.c_str();
      Box child = maybe_paren(layout, n->kids[0].get(), px, 3);
      return row_of({text_box(layout, op, px), std::move(child)});
    }
    case Node::Kind::Binary: {
      if (n->kids.size() != 2) return text_box(layout, n->text, px);
      if (n->text == "/" && !n->implicit) {
        Box num = layout_node(layout, n->kids[0].get(), px, 0);
        Box den = layout_node(layout, n->kids[1].get(), px, 0);
        return frac_of(std::move(num), std::move(den));
      }
      if (n->text == "^") {
        // ^ is right-associative, so (2^3)^2 needs parentheses and 2^3^2 does not.
        Box base = maybe_paren(layout, n->kids[0].get(), px, 4, true);
        Box exp = layout_node(layout, n->kids[1].get(), px * 0.72, 4);
        return sup_of(std::move(base), std::move(exp));
      }
      std::string op = n->text;
      if (n->text == "*") op = "×";
      else if (n->text == "+") op = n->implicit ? " " : " + ";
      else if (n->text == "-") op = " − ";
      else if (n->text == "of") op = " of ";
      else op = " " + n->text + " ";
      int prec = precedence(n);
      Box left = maybe_paren(layout, n->kids[0].get(), px, n->text == "-" ? prec + 1 : prec);
      Box right = maybe_paren(layout, n->kids[1].get(), px, prec, n->text == "-");
      (void)parent_prec;
      return row_of({std::move(left), text_box(layout, op, px), std::move(right)});
    }
    case Node::Kind::Call: {
      if (n->text == "sqrt" && n->kids.size() == 1) {
        return sqrt_of(layout_node(layout, n->kids[0].get(), px, 0));
      }
      std::vector<Box> parts;
      parts.push_back(text_box(layout, n->text + "(", px));
      for (std::size_t i = 0; i < n->kids.size(); ++i) {
        if (i) parts.push_back(text_box(layout, ", ", px));
        parts.push_back(layout_node(layout, n->kids[i].get(), px, 0));
      }
      parts.push_back(text_box(layout, ")", px));
      return row_of(std::move(parts));
    }
    case Node::Kind::Unit: {
      Box coef = n->kids.empty() ? text_box(layout, "", px)
                                 : layout_node(layout, n->kids[0].get(), px, 3);
      Box sym = layout_unit_symbol(layout, n->unit, px);
      return row_of({std::move(coef), text_box(layout, " ", px * 0.4), std::move(sym)});
    }
    case Node::Kind::Convert: {
      Box v = n->kids.empty() ? text_box(layout, "", px) : layout_node(layout, n->kids[0].get(), px, 1);
      Box sym = layout_unit_symbol(layout, n->unit, px);
      return row_of({std::move(v), text_box(layout, " in ", px), std::move(sym)});
    }
    case Node::Kind::Assign: {
      Box rhs = n->kids.empty() ? text_box(layout, "", px) : layout_node(layout, n->kids[0].get(), px, 0);
      return row_of({text_box(layout, n->text + " = ", px), std::move(rhs)});
    }
    case Node::Kind::Aggregate:
      return text_box(layout, n->text == "average" ? "average above" : "sum above", px);
    case Node::Kind::Density: {
      Box vol = n->kids.empty() ? text_box(layout, "", px) : layout_node(layout, n->kids[0].get(), px, 3);
      return row_of({std::move(vol), text_box(layout, " " + n->text, px)});
    }
    case Node::Kind::Phrase: {
      auto kid = [&](std::size_t i) {
        if (i >= n->kids.size()) return text_box(layout, "?", px);
        return layout_node(layout, n->kids[i].get(), px, 0);
      };
      std::vector<Box> parts;
      if (n->text == "off") {
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, "% off ", px));
        parts.push_back(kid(1));
      } else if (n->text == "whatpct") {
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, " is what % of ", px));
        parts.push_back(kid(1));
      } else if (n->text == "ofwhat") {
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, "% of what is ", px));
        parts.push_back(kid(1));
      } else if (n->text == "tip") {
        parts.push_back(text_box(layout, "tip ", px));
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, "% on ", px));
        parts.push_back(kid(1));
        if (n->kids.size() > 2) {
          parts.push_back(text_box(layout, " split ", px));
          parts.push_back(kid(2));
        }
      } else if (n->text == "split") {
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, " split ", px));
        parts.push_back(kid(1));
      } else if (n->text == "increase" || n->text == "decrease") {
        parts.push_back(text_box(layout, n->text + " ", px));
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, " by ", px));
        parts.push_back(kid(1));
        parts.push_back(text_box(layout, "%", px));
      } else if (n->text == "change") {
        parts.push_back(text_box(layout, "% change from ", px));
        parts.push_back(kid(0));
        parts.push_back(text_box(layout, " to ", px));
        parts.push_back(kid(1));
      } else {
        parts.push_back(text_box(layout, n->text, px));
      }
      return row_of(std::move(parts));
    }
  }
  return text_box(layout, n->text, px);
}

void paint_box(const Cairo::RefPtr<Cairo::Context>& cr, const Glib::RefPtr<Pango::Layout>& layout,
               const Box& b, double x, double top) {
  if (b.kind == 0) {
    Pango::FontDescription font("DejaVu Sans");
    font.set_size(static_cast<int>(std::max(8.0, b.gap) * PANGO_SCALE));
    layout->set_font_description(font);
    layout->set_text(b.text);
    cr->move_to(x, top);
    layout->show_in_cairo_context(cr);
    return;
  }
  if (b.kind == 1) {
    double cx = x;
    for (const Box& c : b.ch) {
      const double child_top = top + (b.base - c.base);
      paint_box(cr, layout, c, cx, child_top);
      cx += c.w;
    }
    return;
  }
  if (b.kind == 2 && b.ch.size() == 2) {
    const Box& num = b.ch[0];
    const Box& den = b.ch[1];
    paint_box(cr, layout, num, x + (b.w - num.w) / 2.0, top);
    const double bar = top + num.h + 3;
    cr->set_line_width(1.15);
    cr->move_to(x + 2, bar);
    cr->line_to(x + b.w - 2, bar);
    cr->stroke();
    paint_box(cr, layout, den, x + (b.w - den.w) / 2.0, bar + 3);
    return;
  }
  if (b.kind == 3 && b.ch.size() == 2) {
    const Box& base = b.ch[0];
    const Box& exp = b.ch[1];
    const double base_top = top + (b.h - base.h);
    paint_box(cr, layout, base, x, base_top);
    paint_box(cr, layout, exp, x + base.w + 1, top);
    return;
  }
  if (b.kind == 4 && !b.ch.empty()) {
    const Box& inner = b.ch[0];
    const double y = top + 3;
    const double h = b.h - 4;
    cr->set_line_width(1.2);
    cr->move_to(x + 1, y + h * 0.55);
    cr->line_to(x + 5, y + h * 0.78);
    cr->line_to(x + 12, y + 1);
    cr->line_to(x + b.w - 1, y + 1);
    cr->stroke();
    paint_box(cr, layout, inner, x + 14, top + 4);
  }
}

}  // namespace

PrettyView::PrettyView() {
  set_size_request(120, 74);
  get_style_context()->add_class("entry");
  set_can_focus(false);
}

void PrettyView::show_input(std::unique_ptr<Node> ast, const Value& value, bool fraction, int digits,
                            bool incomplete, const std::string& raw, const std::string& error) {
  ast_ = std::move(ast);
  value_ = value;
  fraction_ = fraction;
  digits_ = digits;
  incomplete_ = incomplete;
  raw_ = raw;
  error_ = error;
  queue_draw();
}

bool PrettyView::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const int w = get_allocated_width();
  const int h = get_allocated_height();
  get_style_context()->render_background(cr, 0, 0, w, h);
  get_style_context()->render_frame(cr, 0, 0, w, h);

  const Gdk::RGBA color = get_style_context()->get_color(get_style_context()->get_state());
  cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), color.get_alpha());

  auto layout = create_pango_layout("");
  const double px = 17;
  Box expr;
  if (ast_) {
    expr = layout_node(layout, ast_.get(), px, 0);
  } else if (!raw_.empty()) {
    expr = text_box(layout, raw_, px);
  } else {
    expr = text_box(layout, "0", px);
    cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), 0.35);
  }

  std::string result;
  bool show_result = false;
  if (!incomplete_ && error_.empty() && value_.ok()) {
    result = value_.format(fraction_, digits_);
    show_result = true;
  } else if (!incomplete_ && !error_.empty() && !raw_.empty()) {
    result = error_;
    show_result = true;
  }

  Box res;
  if (show_result) {
    res = text_box(layout, "=  " + result, 14);
  }

  const double pad = 8;
  // Keep a readable size. A wide result sits beside a narrow formula so a
  // nested fraction is not pushed out of the strip. Very wide results scroll.
  const bool side_by_side = show_result && (expr.w + res.w + 18) <= 520;
  const double block_w = side_by_side ? expr.w + 18 + res.w : std::max(expr.w, show_result ? res.w : 0.0);
  const double block_h = side_by_side ? std::max(expr.h, res.h) : expr.h + (show_result ? res.h + 6 : 0);
  const int want_w = std::max(120, static_cast<int>(std::ceil(block_w + pad * 2)));
  const int want_h = std::max(36, static_cast<int>(std::ceil(block_h + pad * 2)));
  if (want_w != queued_w_ || want_h != queued_h_) {
    queued_w_ = want_w;
    queued_h_ = want_h;
    set_size_request(want_w, want_h);
  }
  (void)w;
  const double scale = 1;

  cr->save();
  const double y0 = pad;
  cr->translate(pad, y0);
  cr->scale(scale, scale);
  cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), ast_ || !raw_.empty() ? 1.0 : 0.35);
  const double expr_y = side_by_side ? (block_h - expr.h) / 2.0 : 0;
  paint_box(cr, layout, expr, 0, expr_y);
  if (show_result) {
    if (!error_.empty()) {
      cr->set_source_rgba(0.55, 0.16, 0.14, 0.95);
    } else {
      cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), 0.82);
    }
    const double res_x = side_by_side ? expr.w + 18 : 0;
    const double res_y = side_by_side ? (block_h - res.h) / 2.0 : expr.h + 6;
    paint_box(cr, layout, res, res_x, res_y);
  }
  cr->restore();
  return true;
}

}  // namespace lc
