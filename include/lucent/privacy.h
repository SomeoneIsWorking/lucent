// Who uses this computer, taken out of a text before it leaves: a log, a bug report, a crash note.
//
// `anonymise` writes `~` for the user's home folder and `<user>` for their name, and `<computer>`
// for the computer's. A home folder is found in every form a program or Wine prints it: with a
// drive letter or none, either slash, slashes doubled by JSON, any letter case. The account
// folder of `/home/...` and `...\Users\...` goes whoever it belongs to.
//
// It cannot know what else is private: a disc's file name, an address, words the player wrote.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lucent::privacy {

// Everything UTF-8.
struct Identity {
  std::vector<std::string> homes; // absolute folders, as this system spells them
  std::vector<std::string> names; // the account's name and the person's own
  std::vector<std::string> computers;
};

// The account this process runs in, and under Wine also the one of the system around it.
Identity this_identity();

// Names shorter than three letters, and those that many computers share ("user", "deck",
// "localhost"), are left where they stand alone, as they would take ordinary words with them.
std::string anonymise(std::string_view text, const Identity &identity);

// With this_identity(). Read once per call, so a long log is given whole, not line by line.
std::string anonymise(std::string_view text);

} // namespace lucent::privacy
