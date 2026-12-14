// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "parse.hpp"
#include "value.hpp"

#include <gtkmm/drawingarea.h>

#include <memory>
#include <string>

namespace lc {

class PrettyView : public Gtk::DrawingArea {
 public:
  PrettyView();
  void show_input(std::unique_ptr<Node> ast, const Value& value, bool fraction, int digits,
                  bool incomplete, const std::string& raw, const std::string& error);

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

 private:
  std::unique_ptr<Node> ast_;
  Value value_;
  bool fraction_ = false;
  int digits_ = 20;
  bool incomplete_ = false;
  std::string raw_;
  std::string error_;
  int queued_w_ = -1;
  int queued_h_ = -1;
};

}  // namespace lc
