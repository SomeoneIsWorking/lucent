#include "lucent/player_devices.h"

#include <algorithm>

namespace lucent::player_devices {
namespace {

constexpr std::size_t kFirst = 0;

bool plays(std::uint32_t playing, std::size_t player) {
  return player < 32 && ((playing >> player) & 1U) != 0;
}

} // namespace

Seats::Seats(std::size_t players) : players_(players), last_used_(players) {
}

const Seats::Entry *Seats::find(std::string_view id) const {
  const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry &entry) {
    return entry.seated.device.id == id;
  });
  return found == entries_.end() ? nullptr : &*found;
}

Seats::Entry *Seats::find(std::string_view id) {
  return const_cast<Entry *>(
      static_cast<const Seats *>(this)->find(id)); // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

// The device that has to leave for `moved` to take the place.
const Seats::Entry *Seats::in_the_way(const Entry &moved, std::size_t player) const {
  const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry &entry) {
    return &entry != &moved && entry.seated.player == player &&
           (player != kFirst || entry.seated.device.kind == moved.seated.device.kind);
  });
  return found == entries_.end() ? nullptr : &*found;
}

bool Seats::has_device(std::size_t player) const {
  return std::any_of(entries_.begin(), entries_.end(), [&](const Entry &entry) {
    return entry.seated.player == player;
  });
}

void Seats::forget_gone() {
  std::erase_if(entries_, [](const Entry &entry) {
    return !entry.seated.connected && !entry.seated.player && !entry.declined;
  });
}

void Seats::arrived(const Device &device) {
  if (device.id.empty()) {
    return;
  }
  Entry *entry = find(device.id);
  if (entry == nullptr) {
    entry = &entries_.emplace_back();
  }
  entry->seated.device = device;
  entry->seated.connected = true;
}

std::optional<std::size_t> Seats::left(std::string_view id) {
  Entry *entry = find(id);
  if (entry == nullptr || !entry->seated.connected) {
    return std::nullopt;
  }
  entry->seated.connected = false;
  const std::optional<std::size_t> player = entry->seated.player;
  forget_gone();
  if (!player || std::any_of(entries_.begin(), entries_.end(), [&](const Entry &other) {
        return other.seated.player == player && other.seated.connected;
      })) {
    return std::nullopt;
  }
  return player;
}

bool Seats::assign(std::string_view id, std::optional<std::size_t> player) {
  Entry *moved = find(id);
  if (moved == nullptr || (player && *player >= players_)) {
    return false;
  }
  const std::vector<Entry> before = entries_;
  const bool first_had_one = has_device(kFirst);
  const std::optional<std::size_t> vacated = moved->seated.player;
  const Entry *in_place = player ? in_the_way(*moved, *player) : nullptr;
  Entry *displaced = in_place != nullptr ? find(in_place->seated.device.id) : nullptr;
  moved->seated.player = player;
  moved->seated.on_arrival = false;
  moved->declined = !player;
  if (displaced != nullptr) {
    displaced->seated.player.reset();
    displaced->seated.on_arrival = false;
    if (vacated && in_the_way(*displaced, *vacated) == nullptr) {
      displaced->seated.player = vacated;
    }
  }
  if (first_had_one && !has_device(kFirst)) {
    entries_ = before;
    return false;
  }
  forget_gone();
  return true;
}

bool Seats::assign_on_arrival(std::string_view id, std::size_t player) {
  Entry *entry = find(id);
  if (entry == nullptr || player >= players_ || entry->declined || entry->seated.player ||
      in_the_way(*entry, player) != nullptr) {
    return false;
  }
  entry->seated.player = player;
  entry->seated.on_arrival = true;
  return true;
}

void Seats::used(std::string_view id) {
  if (const auto player = player_of(id)) {
    last_used_[*player] = id;
  }
}

std::optional<std::size_t> Seats::free_player(std::uint32_t playing) const {
  for (const bool unplugged_too : {false, true}) {
    for (std::size_t player = kFirst + 1; player < players_; ++player) {
      if (!plays(playing, player) &&
          std::none_of(entries_.begin(), entries_.end(), [&](const Entry &entry) {
            return entry.seated.player == player && (entry.seated.connected || !unplugged_too);
          })) {
        return player;
      }
    }
  }
  return std::nullopt;
}

Start Seats::start(std::string_view id, std::uint32_t playing) const {
  const Entry *entry = find(id);
  if (entry == nullptr) {
    return Start::own;
  }
  const std::optional<std::size_t> player = entry->seated.player;
  if (player && *player != kFirst) {
    return plays(playing, *player) ? Start::own : Start::join;
  }
  const auto last = device_of(kFirst);
  const bool first_plays_with_it = player == kFirst && last && last->id == id;
  return first_plays_with_it || !free_player(playing) ? Start::own : Start::ask;
}

bool Seats::go_on(std::string_view id) {
  if (player_of(id) != kFirst && !assign(id, kFirst)) {
    return false;
  }
  used(id);
  return true;
}

std::optional<std::size_t> Seats::join(std::string_view id, std::uint32_t playing) {
  const std::optional<std::size_t> player = free_player(playing);
  const Entry *entry = find(id);
  if (!player || entry == nullptr) {
    return std::nullopt;
  }
  const std::vector<Entry> before = entries_;
  // Only an unplugged device can be there, and its place is given up, not traded.
  if (const Entry *gone = in_the_way(*entry, *player); gone != nullptr) {
    find(gone->seated.device.id)->seated.player.reset();
  }
  if (!assign(id, player)) {
    entries_ = before;
    return std::nullopt;
  }
  used(id);
  return player;
}

std::vector<Seats::Seated> Seats::devices() const {
  std::vector<Seated> all;
  for (const Entry &entry : entries_) {
    if (entry.seated.connected || entry.seated.player) {
      all.push_back(entry.seated);
    }
  }
  return all;
}

std::optional<std::size_t> Seats::player_of(std::string_view id) const {
  const Entry *entry = find(id);
  return entry != nullptr ? entry->seated.player : std::nullopt;
}

std::optional<Device> Seats::device_of(std::size_t player) const {
  if (player >= players_) {
    return std::nullopt;
  }
  const Entry *held = nullptr;
  for (const Entry &entry : entries_) {
    if (entry.seated.player != player || !entry.seated.connected) {
      continue;
    }
    if (entry.seated.device.id == last_used_.at(player)) {
      return entry.seated.device;
    }
    held = held != nullptr ? held : &entry;
  }
  return held != nullptr ? std::optional(held->seated.device) : std::nullopt;
}

std::optional<Device> Seats::device_of(std::size_t player, Kind kind) const {
  for (const Entry &entry : entries_) {
    if (entry.seated.player == player && entry.seated.device.kind == kind) {
      return entry.seated.device;
    }
  }
  return std::nullopt;
}

std::vector<Place> Seats::places() const {
  std::vector<Place> saved;
  for (const Entry &entry : entries_) {
    if (entry.seated.player && entry.seated.device.lasting && !entry.seated.on_arrival) {
      saved.push_back({entry.seated.device.id, entry.seated.device.kind, *entry.seated.player});
    }
  }
  return saved;
}

void Seats::restore(std::span<const Place> places) {
  for (const Place &place : places) {
    if (place.id.empty() || place.player >= players_ || find(place.id) != nullptr) {
      continue;
    }
    Entry entry;
    entry.seated.device = {.id = place.id, .kind = place.kind, .lasting = true};
    entry.seated.player = place.player;
    if (in_the_way(entry, place.player) == nullptr) {
      entries_.push_back(entry);
    }
  }
}

} // namespace lucent::player_devices
