#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Which input device plays for which player of a game on one machine.
namespace lucent::player_devices {

enum class Kind : std::uint8_t {
  keyboard, // with the mouse, or one of several sets of keys on it
  gamepad,
};

struct Device {
  std::string
      id; // the consumer's: unique among the devices, and the same whenever this one comes back
  Kind kind = Kind::gamepad;
  bool lasting = true; // whether the id means the same device in the next run, so that its place is
                       // worth saving
};

struct Place {
  std::string id;
  Kind kind = Kind::gamepad;
  std::size_t player = 0;
};

// What Start on a device means.
enum class Start : std::uint8_t {
  own,  // its player is in the game and plays with it: the game's own Start
  join, // its player is not in the game yet
  ask,  // go on as the first player (Seats::go_on), or join as another (Seats::join)?
};

// The first player may hold one device of each kind and change between them at will, and always
// keeps one. Every other player holds one device. A device that is unplugged keeps its place for
// when it comes back. One thread at a time.
class Seats {
public:
  explicit Seats(std::size_t players);

  // A device is plugged in; one that had a place is back in it.
  void arrived(const Device &device);
  // It is unplugged. The player who now has nothing to play with, for a game that pauses then.
  std::optional<std::size_t> left(std::string_view id);

  // Gives a device to a player, or to nobody. The one that has to make room goes where the device
  // came from, if it may. False, with nothing changed, for a device or player there is not, or if
  // the first player would be left with none.
  bool assign(std::string_view id, std::optional<std::size_t> player);
  // For a device just plugged in, without anyone having chosen: only into a place that is free, and
  // not if the player took the device from everybody in this run.
  bool assign_on_arrival(std::string_view id, std::size_t player);

  // A button, key or stick of the device was used.
  void used(std::string_view id);
  // Before used() is told of the same press. Bit n of `playing`: player n is in the game.
  [[nodiscard]] Start start(std::string_view id, std::uint32_t playing) const;
  // The two answers to Start::ask. join() gives the device to the first player not in the game, and
  // names them.
  bool go_on(std::string_view id);
  std::optional<std::size_t> join(std::string_view id, std::uint32_t playing);

  struct Seated {
    Device device;
    std::optional<std::size_t> player;
    bool connected = false;
    bool on_arrival = false; // got its place from assign_on_arrival
  };
  // Those plugged in, and those that have a place; in the order they were first seen.
  [[nodiscard]] std::vector<Seated> devices() const;
  [[nodiscard]] std::optional<std::size_t> player_of(std::string_view id) const;
  // The device the player used last, for the buttons a prompt names; else one they hold that is
  // plugged in.
  [[nodiscard]] std::optional<Device> device_of(std::size_t player) const;
  [[nodiscard]] std::optional<Device> device_of(std::size_t player, Kind kind) const;

  // The places worth saving, and putting them back at the start of the next run, before any device
  // arrives. What breaks the rules above is left out.
  [[nodiscard]] std::vector<Place> places() const;
  void restore(std::span<const Place> places);

private:
  struct Entry {
    Seated seated;
    bool declined = false; // taken from everybody by hand
  };

  [[nodiscard]] const Entry *find(std::string_view id) const;
  Entry *find(std::string_view id);
  [[nodiscard]] const Entry *in_the_way(const Entry &moved, std::size_t player) const;
  [[nodiscard]] std::optional<std::size_t> free_player(std::uint32_t playing) const;
  [[nodiscard]] bool has_device(std::size_t player) const;
  void forget_gone();

  std::size_t players_;
  std::vector<Entry> entries_;
  std::vector<std::string> last_used_; // by player
};

} // namespace lucent::player_devices
