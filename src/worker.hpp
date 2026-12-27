// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "tape.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <glibmm/dispatcher.h>

namespace lc {

struct CalcRequest {
  std::uint64_t generation = 0;
  int doc = 0;
  std::vector<std::string> inputs;
  // Parallel to inputs. Empty means every line was entered in decimal.
  std::vector<int> input_bases;
  std::vector<char> programmer_lines;
  std::vector<int> word_bits_lines;
  std::vector<char> word_signed_lines;
  std::vector<char> rpn_lines;
  std::vector<Value> rpn_results;
  std::vector<std::string> rpn_errors;
  Options opt;
  int edited = -1;
  std::string preview;
  int preview_at = -1;
};

struct CalcResult {
  std::uint64_t generation = 0;
  int doc = 0;
  bool cancelled = false;
  std::vector<TapeLine> lines;
  EvalOutput preview;
  bool have_preview = false;
};

// One worker. A newer request cancels the one in flight. Results are
// delivered on the GTK thread through the dispatcher.
class CalcWorker {
 public:
  CalcWorker();
  ~CalcWorker();

  void submit(CalcRequest request);
  void cancel();
  bool take(CalcResult& out);
  Glib::Dispatcher& dispatcher() { return dispatcher_; }

 private:
  void loop();
  CalcResult run(const CalcRequest& request);

  Tape cached_;
  int cached_doc_ = -1;
  int cached_stamp_ = 0;

  Glib::Dispatcher dispatcher_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::thread thread_;
  bool stop_ = false;
  bool have_job_ = false;
  CalcRequest pending_;
  bool have_result_ = false;
  CalcResult result_;
  std::atomic<bool> cancel_{false};
};

}  // namespace lc
