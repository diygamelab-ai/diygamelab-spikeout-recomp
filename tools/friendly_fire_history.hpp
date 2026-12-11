#pragma once

#include "friendly_fire_journal.hpp"

#include <charconv>
#include <set>
#include <tuple>

namespace tools {

struct FriendlyFireHistory {
    struct Totals {
        FriendlyFireTotals taken, dealt;
    };
    struct Match {
        std::string room;
        std::filesystem::file_time_type last_write{};
        DamageJournal::MatchTime time;
        Totals totals;
    };
    struct Player {
        std::string name;
        bool registered = false;
        Totals totals;
        std::map<std::string, Match> matches;
    };
    std::map<std::string, Player> players;

    static FriendlyFireHistory read(const std::filesystem::path& folder, const std::string& account) {
        FriendlyFireHistory history;
        if (account.empty()) return history;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            const auto& path = it->path();
            if (path.extension() != ".csv" || !upload_id(path.stem().string())) continue;
            const auto written = it->last_write_time(ec);
            if (ec) { ec.clear(); continue; }
            history.read_file(path, written, account);
        }
        return history;
    }

private:
    static bool hex(std::string_view value, std::size_t len) {
        return value.size() == len && value.find_first_not_of("0123456789abcdef") == std::string_view::npos;
    }
    static bool upload_id(std::string_view value) { return hex(value, 32); }

    // The journal writes quoted text with doubled quotes and flattens line breaks.
    static std::vector<std::string> csv_fields(std::string_view line) {
        if (line.ends_with('\r')) line.remove_suffix(1);
        std::vector<std::string> fields(1);
        bool quoted = false;
        for (std::size_t i = 0; i < line.size(); ++i) {
            const char ch = line[i];
            if (ch == '"' && quoted && i + 1 < line.size() && line[i + 1] == '"') {
                fields.back() += ch;
                ++i;
            } else if (ch == '"') quoted = !quoted;
            else if (ch == ',' && !quoted) fields.emplace_back();
            else fields.back() += ch;
        }
        if (quoted) fields.clear();
        return fields;
    }

    static std::optional<uint64_t> number(const std::string& field) {
        uint64_t result = 0;
        const char* end = field.data() + field.size();
        const auto parsed = std::from_chars(field.data(), end, result);
        if (parsed.ec != std::errc() || parsed.ptr != end) return std::nullopt;
        return result;
    }

    static std::string legacy_owner(std::filesystem::path csv) {
        for (const char* ext : {".pending.jsonl", ".synced.jsonl"}) {
            std::ifstream file(csv.replace_extension(ext));
            for (std::string line; std::getline(file, line);) {
                const auto row = net::Json::parse(line);
                if (row && (*row)["type"].as_string() == "hit" && !(*row)["account"].as_string().empty())
                    return (*row)["account"].as_string();
            }
        }
        return {};
    }

    void read_file(const std::filesystem::path& path, std::filesystem::file_time_type written, const std::string& account) {
        std::ifstream file(path);
        std::string line;
        if (!std::getline(file, line)) return;
        const auto header = csv_fields(line);
        const std::vector<std::string> columns{"room", "frame", "attacker_seat", "victim_seat", "damage_hp", "ko",
                                               "attacker_account", "victim_account", "attacker_game_name", "victim_game_name"};
        if (header != columns && (header.size() != 13 || !std::equal(columns.begin(), columns.end(), header.begin()) ||
                                  header[10] != "recorded_account" || header[11] != "direction" || header[12] != "event_index")) return;
        const bool legacy = header.size() == columns.size();
        const auto owner = legacy ? legacy_owner(path) : std::string();
        if (!owner.empty() && owner != account) return;
        std::set<std::tuple<std::string, uint64_t, uint64_t>> seen;
        std::map<std::string, DamageJournal::MatchTime> times;
        while (std::getline(file, line) && !file.eof()) {
            auto row = csv_fields(line);
            if (row.size() != header.size() || !hex(row[0], 16)) continue;
            const auto frame = number(row[1]), attacker = number(row[2]), victim = number(row[3]), hp = number(row[4]), ko = number(row[5]);
            if (!frame || !attacker || !victim || *attacker < 1 || *attacker > net::kMaxSeats ||
                *victim < 1 || *victim > net::kMaxSeats || *attacker == *victim ||
                !hp || *hp == 0 || *hp > 65535 || !ko || *ko > 1) continue;
            const bool outgoing = row[6] == account && row[7] != account;
            const bool incoming = row[7] == account && row[6] != account;
            if (!outgoing && !incoming) continue;
            if (legacy) {
                // Two account names in a legacy CSV identify the hit, but a side journal is needed to identify the recorder.
                if (owner.empty() && !row[6].empty() && !row[7].empty()) continue;
            } else {
                const auto index = number(row[12]);
                if (row[10] != account || row[11] != (outgoing ? "dealt" : "taken") ||
                    !index || !seen.emplace(row[0], *frame, *index).second) continue;
            }
            const auto& peer = row[outgoing ? 7 : 6];
            auto alias = row[outgoing ? 9 : 8];
            if (alias.size() > 1 && alias.front() == '\'' && std::string_view("=+-@").find(alias[1]) != std::string_view::npos) alias.erase(0, 1);
            const auto seat = std::to_string(outgoing ? *victim : *attacker) + "P";
            const auto label = !peer.empty() ? peer : (alias.empty() ? seat : alias);
            // A game name alone does not identify a guest across matches.
            const auto key = !peer.empty() ? "account/" + peer : "guest/" + row[0] + "/" + seat + "/" + alias;
            auto& player = players[key];
            player.name = label;
            player.registered = !peer.empty();
            auto& match = player.matches[row[0]];
            match.room = row[0];
            if (match.last_write == std::filesystem::file_time_type{} || written > match.last_write) match.last_write = written;
            const auto [at, inserted] = times.try_emplace(row[0]);
            if (inserted) at->second = DamageJournal::match_time(path, row[0]);
            const auto timing = at->second;
            if (timing.started && (!match.time.started || timing.started < match.time.started)) match.time.started = timing.started;
            match.time.ended = std::max(match.time.ended, timing.ended);
            FriendlyFireHit hit;
            hit.hp = static_cast<int>(*hp);
            hit.ko = *ko != 0;
            (outgoing ? player.totals.dealt : player.totals.taken).add(hit);
            (outgoing ? match.totals.dealt : match.totals.taken).add(hit);
        }
    }
};

} // namespace tools
