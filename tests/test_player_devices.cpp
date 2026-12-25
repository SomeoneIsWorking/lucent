#include "lucent/player_devices.h"

#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {
int failures = 0;

#define CHECK(condition)                                                                           \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " << #condition << "\n";           \
      ++failures;                                                                                  \
    }                                                                                              \
  } while (false)

using lucent::player_devices::Device;
using lucent::player_devices::Kind;
using lucent::player_devices::Place;
using lucent::player_devices::Seats;
using lucent::player_devices::Start;

constexpr std::uint32_t kAlone = 0b01;
constexpr std::uint32_t kBoth = 0b11;

Device keys() {
  return {.id = "keyboard", .kind = Kind::keyboard};
}
Device pad(const char *id) {
  return {.id = id};
}
std::string id_of(const std::optional<Device> &device) {
  return device ? device->id : std::string();
}

// The first player with the keyboard and pad A.
Seats at_home(std::size_t players = 2) {
  Seats seats(players);
  seats.arrived(keys());
  seats.arrived(pad("a"));
  CHECK(seats.assign("keyboard", 0));
  CHECK(seats.assign_on_arrival("a", 0));
  return seats;
}

void start_asks_only_when_it_could_mean_two_things() {
  Seats seats = at_home();
  CHECK(!seats.join("nothing", kAlone));
  seats.used("a");
  CHECK(seats.start("a", kAlone) == Start::own);
  seats.used("keyboard");
  CHECK(seats.start("a", kAlone) == Start::ask);
  CHECK(seats.start("a", kBoth) == Start::own); // no place is free
  CHECK(seats.go_on("a"));
  CHECK(seats.start("a", kAlone) == Start::own);
  CHECK(id_of(seats.device_of(0)) == "a");
  seats.used("keyboard");
  CHECK(seats.join("a", kAlone) == 1);
  CHECK(seats.player_of("a") == 1 && id_of(seats.device_of(0)) == "keyboard");
  CHECK(seats.start("a", kAlone) == Start::join); // left the game, kept the place
  CHECK(seats.start("a", kBoth) == Start::own);
}

void a_strange_device_asks() {
  Seats seats = at_home();
  seats.arrived(pad("b"));
  CHECK(!seats.assign_on_arrival("b", 0));
  seats.used("a");
  CHECK(seats.start("b", kAlone) == Start::ask);
  CHECK(seats.go_on("b"));
  CHECK(seats.player_of("b") == 0 && !seats.player_of("a"));
  CHECK(seats.join("a", kAlone) == 1);
}

void a_move_trades_places() {
  Seats seats = at_home(4);
  seats.arrived(pad("b"));
  CHECK(seats.assign("b", 1));
  CHECK(seats.assign("b", 0)); // A goes where B was
  CHECK(seats.player_of("b") == 0 && seats.player_of("a") == 1);
  CHECK(seats.assign("keyboard",
                     1)); // one device for all but the first; the first has a pad, so A is out
  CHECK(seats.player_of("keyboard") == 1 && !seats.player_of("a"));
  CHECK(!seats.assign("b", 2)); // the first player's last
  CHECK(seats.player_of("b") == 0);
  CHECK(!seats.assign("b", std::nullopt));
  CHECK(seats.assign("b", 1)); // the keyboard comes back for it
  CHECK(seats.player_of("keyboard") == 0 && seats.player_of("b") == 1);
  CHECK(!seats.assign("b", 4) && !seats.assign("nothing", 1));
}

void unplugged_keeps_its_place() {
  Seats seats = at_home();
  CHECK(!seats.left("a")); // the first player still has the keyboard
  CHECK(seats.player_of("a") == 0 && seats.devices().size() == 2);
  seats.arrived(pad("a"));
  CHECK(seats.join("a", kAlone) == 1);
  CHECK(seats.left("a") == 1);
  CHECK(!seats.left("a"));
  CHECK(!seats.device_of(1) && id_of(seats.device_of(1, Kind::gamepad)) == "a");
  seats.arrived(pad("a"));
  CHECK(seats.player_of("a") == 1 && id_of(seats.device_of(1)) == "a");
  // Another joins in place of one that is gone, which then plays for nobody.
  CHECK(seats.left("a") == 1);
  seats.arrived(pad("b"));
  CHECK(seats.join("b", kAlone) == 1);
  CHECK(!seats.player_of("a") && seats.devices().size() == 2);
}

void the_last_device_of_the_first_player_cannot_join() {
  Seats seats(2);
  seats.arrived(pad("a"));
  seats.arrived(pad("b"));
  CHECK(seats.assign("a", 0) && seats.assign("b", 1));
  CHECK(seats.left("b") == 1);
  CHECK(!seats.join("a", kAlone));
  CHECK(seats.player_of("a") == 0 && seats.player_of("b") == 1);
}

void a_device_taken_away_does_not_come_back_by_itself() {
  Seats seats = at_home();
  CHECK(seats.assign("a", std::nullopt));
  CHECK(!seats.left("a"));
  seats.arrived(pad("a"));
  CHECK(!seats.assign_on_arrival("a", 0));
  CHECK(seats.assign("a", 0));
}

void places_are_saved_and_put_back() {
  Seats seats = at_home(4);
  CHECK(seats.places().size() == 1); // nobody chose pad A
  seats.arrived(pad("b"));
  seats.arrived({.id = "nameless", .lasting = false});
  CHECK(seats.assign("b", 1) && seats.assign("nameless", 2));
  const std::vector<Place> saved = seats.places();
  CHECK(saved.size() == 2);

  Seats next(4);
  next.restore(saved);
  CHECK(!next.device_of(1));
  next.arrived(pad("b"));
  CHECK(id_of(next.device_of(1)) == "b" && next.player_of("keyboard") == 0);

  const std::vector<Place> broken{{"x", Kind::gamepad, 1},
                                  {"y", Kind::keyboard, 1},
                                  {"x", Kind::gamepad, 2},
                                  {"z", Kind::gamepad, 9}};
  Seats mended(4);
  mended.restore(broken);
  CHECK(mended.places().size() == 1);
}

} // namespace

int main() {
  start_asks_only_when_it_could_mean_two_things();
  a_strange_device_asks();
  a_move_trades_places();
  unplugged_keeps_its_place();
  the_last_device_of_the_first_player_cannot_join();
  a_device_taken_away_does_not_come_back_by_itself();
  places_are_saved_and_put_back();
  return failures == 0 ? 0 : 1;
}
