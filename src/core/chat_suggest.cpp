#include "core/chat_suggest.h"

#include <algorithm>
#include <array>

#include "core/navigation.h"
#include "core/player_name.h"

namespace dnd {
namespace {

// Имена команд по алфавиту (так же идут строки подсказки). Разбор берёт их
// отсюда же через ChatCommandName, поэтому новое имя не может появиться
// только в подсказке или только в разборе.
constexpr std::array<ChatCommandInfo, 35> kChatCommands{
    {
        {"/aoe", ChatCommandKind::kAoe, true, true},
        {"/armor", ChatCommandKind::kArmor, false, true},
        {"/background", ChatCommandKind::kBackground, false, true},
        {"/cast", ChatCommandKind::kCast, false, true},
        {"/check", ChatCommandKind::kCheck, true, true},
        {"/claim", ChatCommandKind::kClaim, false, false},
        {"/class", ChatCommandKind::kClass, false, true},
        {"/damage", ChatCommandKind::kDamage, false, true},
        {"/deathsave", ChatCommandKind::kDeathSave, false, false},
        {"/equip", ChatCommandKind::kEquip, false, true},
        {"/fall", ChatCommandKind::kFall, true, true},
        {"/feat", ChatCommandKind::kFeat, false, true},
        {"/heal", ChatCommandKind::kHeal, false, true},
        {"/inspiration", ChatCommandKind::kInspiration, true, false},
        {"/kick", ChatCommandKind::kKick, true, true},
        {"/light", ChatCommandKind::kLight, false, true},
        {"/longrest", ChatCommandKind::kRest, true, false, true},
        {"/map", ChatCommandKind::kMapImage, true, true},
        {"/maxhp", ChatCommandKind::kMaxHp, false, true},
        {"/owner", ChatCommandKind::kOwner, true, true},
        {"/ping", ChatCommandKind::kPing, false, false},
        {"/portrait", ChatCommandKind::kPortrait, false, true},
        {"/rename", ChatCommandKind::kRename, true, true},
        {"/rest", ChatCommandKind::kRest, true, true},
        {"/reveal", ChatCommandKind::kReveal, true, false},
        {"/roll", ChatCommandKind::kRoll, false, true},
        {"/scene", ChatCommandKind::kSceneList, true, true},
        {"/shield", ChatCommandKind::kShield, false, true},
        {"/species", ChatCommandKind::kSpecies, false, true},
        {"/stabilize", ChatCommandKind::kStabilize, true, false},
        {"/subclass", ChatCommandKind::kSubclass, false, true},
        {"/time", ChatCommandKind::kTime, true, true},
        {"/unequip", ChatCommandKind::kUnequip, false, false},
        {"/unreveal", ChatCommandKind::kUnreveal, true, false},
        {"/xp", ChatCommandKind::kXp, true, true},
    },
};

}  // namespace

auto ChatCommands() -> std::span<const ChatCommandInfo> {
  return kChatCommands;
}

auto ChatCommandName(ChatCommandKind kind, std::size_t alternative)
    -> std::string_view {
  // Сначала основное имя вида, потом его синонимы: таблица по алфавиту, и
  // один только её порядок не отличил бы /longrest от основного /rest.
  std::size_t seen = 0;
  for (int pass = 0; pass < 2; ++pass) {
    const bool want_alias = pass == 1;
    for (const ChatCommandInfo& info : kChatCommands) {
      if (info.kind != kind || info.alias != want_alias) {
        continue;
      }
      if (seen == alternative) {
        return info.name;
      }
      ++seen;
    }
  }
  return {};
}

auto ChatSuggest::Update(std::string_view text, bool is_dm) -> void {
  if (text == text_ && is_dm == is_dm_) {
    return;
  }
  text_ = std::string(text);
  is_dm_ = is_dm;
  dismissed_ = false;
  selected_ = 0;
  first_row_ = 0;
  matches_.clear();
  if (text.empty() || text.front() != '/') {
    return;
  }
  // Сравнение без учёта регистра: «/RO» находит «/roll».
  const std::string key = PlayerNameKey(text);
  const std::span<const ChatCommandInfo> commands = ChatCommands();
  for (std::size_t i = 0; i < commands.size(); ++i) {
    const ChatCommandInfo& info = commands[i];
    if (info.dm_only && !is_dm) {
      continue;
    }
    if (PlayerNameKey(info.name).starts_with(key)) {
      matches_.push_back(i);
    }
  }
}

auto ChatSuggest::Close() -> void { dismissed_ = true; }

auto ChatSuggest::Open() const -> bool {
  return !dismissed_ && !matches_.empty();
}

auto ChatSuggest::Select(std::size_t index) -> bool {
  if (!Open() || index >= matches_.size()) {
    return false;
  }
  selected_ = index;
  first_row_ = FollowRow(selected_, first_row_, matches_.size(),
                         kChatSuggestVisibleRows);
  return true;
}

auto ChatSuggest::Move(int delta) -> bool {
  if (!Open()) {
    return false;
  }
  selected_ = WrapIndex(selected_, delta, matches_.size());
  first_row_ = FollowRow(selected_, first_row_, matches_.size(),
                         kChatSuggestVisibleRows);
  return true;
}

auto ChatSuggest::Accept(std::string& out) -> bool {
  if (!Open()) {
    return false;
  }
  const ChatCommandInfo& info = ChatCommands()[matches_[selected_]];
  out = std::string(info.name);
  if (info.has_args) {
    out += ' ';
  }
  // Текст поля уже стал командой: повторный Enter отправит её, а не
  // подставит ещё раз ту же строку.
  text_ = out;
  dismissed_ = true;
  return true;
}

auto ChatSuggest::Scroll(int delta) -> void {
  if (!Open()) {
    return;
  }
  first_row_ =
      ScrollWindow(first_row_, delta, matches_.size(), kChatSuggestVisibleRows);
  selected_ = ClampRowToWindow(selected_, first_row_, matches_.size(),
                               kChatSuggestVisibleRows);
}

auto ChatSuggest::SetFirstRow(std::size_t offset) -> void {
  if (!Open()) {
    return;
  }
  const std::size_t window = kChatSuggestVisibleRows;
  const std::size_t max_first =
      matches_.size() > window ? matches_.size() - window : 0;
  first_row_ = std::min(offset, max_first);
  selected_ = ClampRowToWindow(selected_, first_row_, matches_.size(), window);
}

}  // namespace dnd
