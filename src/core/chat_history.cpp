#include "core/chat_history.h"

#include <utility>

namespace dnd {

auto ChatHistory::Push(std::string_view line) -> void {
  if (!line.empty() && (lines_.empty() || lines_.back() != line)) {
    if (lines_.size() >= kMaxChatHistoryLines) {
      lines_.erase(lines_.begin());
    }
    lines_.emplace_back(line);
  }
  Reset();
}

auto ChatHistory::Previous(std::string_view draft, std::string& out) -> bool {
  if (!browsing_) {
    if (lines_.empty() || !draft.empty()) {
      return false;
    }
    draft_.assign(draft);
    index_ = lines_.size() - 1;
    browsing_ = true;
    out = lines_[index_];
    return true;
  }
  if (index_ == 0) {
    return false;
  }
  --index_;
  out = lines_[index_];
  return true;
}

auto ChatHistory::Next(std::string& out) -> bool {
  if (!browsing_) {
    return false;
  }
  if (index_ + 1 < lines_.size()) {
    ++index_;
    out = lines_[index_];
    return true;
  }
  out = std::move(draft_);
  Reset();
  return true;
}

auto ChatHistory::Reset() -> void {
  browsing_ = false;
  index_ = 0;
  draft_.clear();
}

}  // namespace dnd
