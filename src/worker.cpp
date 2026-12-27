// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "worker.hpp"

namespace lc {

CalcWorker::CalcWorker() = default;

CalcWorker::~CalcWorker() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    stop_ = true;
    cancel_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void CalcWorker::submit(CalcRequest request) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    pending_ = std::move(request);
    have_job_ = true;
    cancel_ = true;
    if (!thread_.joinable()) thread_ = std::thread([this] { loop(); });
  }
  cv_.notify_all();
}

void CalcWorker::cancel() {
  cancel_ = true;
}

bool CalcWorker::take(CalcResult& out) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!have_result_) return false;
  out = std::move(result_);
  have_result_ = false;
  return true;
}

int option_stamp(const Options& opt) {
  int stamp = opt.digits * 3 + (opt.fraction ? 1 : 0) + (opt.degrees ? 2 : 0);
  stamp = stamp * 17 + opt.word_bits + (opt.word_signed ? 1 : 0);
  stamp = stamp * 17 + opt.input_base + (opt.programmer ? 8 : 0);
  stamp = stamp * 17 + opt.typography_dpi + opt.em_pixels * 64;
  return stamp;
}

CalcResult CalcWorker::run(const CalcRequest& request) {
  Engine engine;
  CalcResult result;
  result.generation = request.generation;
  result.doc = request.doc;
  Options opt = request.opt;
  opt.cancel = &cancel_;
  const int stamp = option_stamp(opt);
  bool fresh = cached_doc_ != request.doc || cached_.lines.size() != request.inputs.size() ||
               cached_stamp_ != stamp || request.edited == -1;
  auto apply_modes = [&](Tape& tape) {
    for (std::size_t i = 0; i < tape.lines.size(); ++i) {
      int base = 10;
      bool programmer = false;
      int bits = 64;
      bool signed_mode = false;
      if (i < request.input_bases.size()) base = request.input_bases[i];
      if (i < request.programmer_lines.size()) programmer = request.programmer_lines[i] != 0;
      if (i < request.word_bits_lines.size()) bits = request.word_bits_lines[i];
      if (i < request.word_signed_lines.size()) signed_mode = request.word_signed_lines[i] != 0;
      TapeLine& line = tape.lines[i];
      if (line.input_base != base || line.programmer != programmer || line.word_bits != bits ||
          line.word_signed != signed_mode) {
        line.input_base = base;
        line.programmer = programmer;
        line.word_bits = bits;
        line.word_signed = signed_mode;
        line.analyzed = false;
      }
      const bool rpn = i < request.rpn_lines.size() && request.rpn_lines[i] != 0;
      if (rpn) {
        line.rpn = true;
        line.kind = LineKind::Rpn;
        line.analyzed = true;
        if (i < request.rpn_results.size()) line.result = request.rpn_results[i];
        if (i < request.rpn_errors.size()) line.error = request.rpn_errors[i];
      }
    }
  };
  if (!fresh) {
    int changes = 0;
    for (std::size_t i = 0; i < request.inputs.size(); ++i) {
      if (cached_.lines[i].input != request.inputs[i]) {
        cached_.set_line(static_cast<int>(i), request.inputs[i]);
        ++changes;
      }
    }
    if (changes > 1) fresh = true;
  }
  if (fresh) {
    cached_.clear();
    for (const std::string& line : request.inputs) cached_.add_line(line);
    apply_modes(cached_);
    cached_.recalculate(engine, opt);
  } else if (request.edited >= 0) {
    apply_modes(cached_);
    cached_.recalculate_from(engine, opt, request.edited);
  } else {
    apply_modes(cached_);
  }
  cached_doc_ = request.doc;
  cached_stamp_ = stamp;
  if (cancel_.load(std::memory_order_relaxed)) {
    result.cancelled = true;
    cached_doc_ = -1;
    return result;
  }
  result.lines = cached_.lines;
  if (!request.preview.empty()) {
    Environment env = request.preview_at >= 0 ? cached_.environment_before(request.preview_at) : cached_.env;
    result.preview = engine.preview(request.preview, env, opt);
    result.have_preview = true;
  }
  if (cancel_.load(std::memory_order_relaxed)) {
    result.cancelled = true;
    cached_doc_ = -1;
  }
  return result;
}

void CalcWorker::loop() {
  while (true) {
    CalcRequest job;
    {
      std::unique_lock<std::mutex> lock(mu_);
      cv_.wait(lock, [&] { return stop_ || have_job_; });
      if (stop_) return;
      job = std::move(pending_);
      have_job_ = false;
      cancel_ = false;
    }
    CalcResult result = run(job);
    bool publish = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!cancel_.load(std::memory_order_relaxed) && !result.cancelled && !have_job_) {
        result_ = std::move(result);
        have_result_ = true;
        publish = true;
      }
    }
    if (publish) dispatcher_.emit();
  }
}

}  // namespace lc
