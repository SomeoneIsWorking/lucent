// A Wine prefix whose Wine changes: a player's saves and games' settings stay where the games look.
// Everything here works on files, without starting a Wine. Failures throw
// std::filesystem::filesystem_error or std::runtime_error.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lucent::wine_prefix {

// The user's folder. Proton's Wine names the user `steamuser`, every other Wine the login name;
// both names lead to one folder, so a game finds its saves whichever Wine runs it. `users` is the
// prefix's `drive_c/users`.

// The name a plain Wine gives the user; empty where there is none.
std::string login();

// Makes the second name a link to the folder that is there. Where each Wine made a folder of its
// own, the login's files move into `steamuser`'s (`merge_files`), what games wrote through its
// links into the player's own folders is copied there, and the emptied folder stays as
// `<login>.before-joined`. Nothing happens before a Wine has made `users`.
void join_user_folders(const std::filesystem::path &users, const std::string &login);

// Makes the user's folder, its second name and the folders a plain Wine would otherwise link to the
// player's own (`Documents`, `Desktop`...). What is there already stays.
void make_user_folders(const std::filesystem::path &users, const std::string &login);

// The user's folder, also before anything made it.
std::filesystem::path user_folder(const std::filesystem::path &users, const std::string &login);

// A prefix holds system files for one processor, and a Wine for another cannot open it: on a Mac
// the arm64 Wine and the Intel builds that run under Rosetta. Each kind has a prefix of its own,
// and a player's files are in both.

// `shared` when `wine` can open it, or when nothing says otherwise; else `<shared>-<processor>`.
std::filesystem::path prefix_for(const std::filesystem::path &shared,
                                 const std::filesystem::path &wine);

// The prefixes beside `root` that hold games' settings: `shared` and its `<shared>-<processor>`s.
std::vector<std::filesystem::path> other_prefixes(const std::filesystem::path &shared,
                                                  const std::filesystem::path &root);

// Makes `own`'s users and ProgramData lead to `shared`'s. Files `own` had there first move across
// as `merge_files` moves them, and the emptied folders stay as `<name>.before-joined`.
void share_folders(const std::filesystem::path &shared, const std::filesystem::path &own,
                   const std::string &login);

// Whether `wine`'s next start updates `prefix`, which takes seconds: another build set it up last.
// False for a build without a wine.inf and a prefix whose updates are off.
bool needs_update(const std::filesystem::path &prefix, const std::filesystem::path &wine);

// Whether a wineserver runs in the prefix; never on Windows.
bool is_in_use(const std::filesystem::path &prefix);

// The games' keys under HKCU `Software` (settings, and for some games the progress), as Wine keeps
// them in a prefix's `user.reg`.

// Adds to `to` the keys only `from` has and those it has newer. A key it replaces is kept at the
// end of `to`'s `user.reg.older`. Where `to` has no `user.reg` yet it starts with them, and Wine
// adds its own on its first start there.
void carry_game_keys(const std::filesystem::path &from, const std::filesystem::path &to);

// How many keys the prefix's `user.reg` has.
std::size_t registry_keys(const std::filesystem::path &prefix);

// Moves every regular file under `from` to the same place under `to`, names matched as Windows
// matches them. Of two different files the newer stays and the older is kept beside it as
// `<name>.older-<origin>`; of two equal ones `from`'s stays where it is. Links are left.
void merge_files(const std::filesystem::path &from, const std::filesystem::path &to,
                 std::string_view origin);

// `relative`, spelled as Windows takes it (`\` or `/`, any case), under `folder` as its entries are
// spelled; a part that is not there keeps the given spelling.
std::filesystem::path path_under(const std::filesystem::path &folder, std::string_view relative);

// The build's own copy of a Windows system file for `processor` (`aarch64`, `x86_64` or `i386`);
// empty when it is not where builds have them. `wine` is the build's binary.
std::filesystem::path builtin_file(const std::filesystem::path &wine, const std::string &processor,
                                   const std::string &name);

// What the PE file at `path` runs on: `arm64` or `x86_64`; empty for anything else.
std::string processor_of(const std::filesystem::path &path);

} // namespace lucent::wine_prefix
