module meng.agent;

import std;
import mlibs.json;
import openas;

namespace meng::agent {

std::expected<std::string, std::string> Exchange::ask(std::string_view request, Heard heard) {
    const auto read = mlibs::json::Document::parse(request, "the request");
    constexpr std::string_view is_one = R"(a request is an object with an `op`: {"op":"describe"})";
    if (!read) return std::unexpected(std::format("{} ({})", is_one, read.error().text()));
    const auto root = read->root();
    if (!root.is_object() || !root["op"].is_string()) return std::unexpected(std::string(is_one));
    if (root["id"]) return std::unexpected("a request passed on is numbered by who passes it on: leave `id` out");
    const std::uint64_t number = ++last_;
    asked_.emplace(number, std::move(heard));
    return std::format("{{\"id\":{},{}\n", number, root.dump().substr(1));
}

void Exchange::hear(std::string_view bytes) {
    rest_ += bytes;
    std::size_t from = 0;
    for (auto end = rest_.find('\n'); end != std::string::npos; from = end + 1, end = rest_.find('\n', from)) {
        const std::string line = rest_.substr(from, end - from);
        const auto        record = mlibs::json::Document::parse(line, "a record");
        if (!record || !record->root().is_object()) continue;
        const auto asked = asked_.find(static_cast<std::uint64_t>(record->root()["re"].integer().value_or(0)));
        if (asked == asked_.end()) continue;
        const bool last = record->root()["kind"].text().value_or("") == "result";
        // (Taken out first: whoever hears may ask again.)
        const Heard heard = last ? std::move(asked->second) : asked->second;
        if (last) asked_.erase(asked);
        heard(line, last);
    }
    rest_.erase(0, from);
}

void Exchange::end(std::string_view why) {
    for (const auto& [number, heard] : std::exchange(asked_, {})) {
        heard(std::format(R"({{"kind":"error","code":"{}","message":{}}})", openas::error_code::failed, json_text(why)), false);
        heard(std::format(R"({{"kind":"result","exitCode":{}}})", openas::exit_code::failed), true);
    }
    rest_.clear();
}

}  // namespace meng::agent
