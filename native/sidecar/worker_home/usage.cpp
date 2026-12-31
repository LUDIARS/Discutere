#include "worker_home/usage.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "base/fsutil.hpp"
#include "base/strings.hpp"

namespace di::worker_home {

namespace {

constexpr std::array<const char*, 4> kTokenKeys{"input_tokens", "output_tokens", "cache_read_input_tokens", "cache_creation_input_tokens"};
constexpr JsonLimits kLineLimits{32u << 20, 1'000'000, 64};

struct Line {
    std::array<std::optional<double>, kTokenKeys.size()> tokens;
    std::string model;
};

std::optional<Line> parse_line(const std::string& text) {
    const auto parsed = parse_json(text, kLineLimits);
    if (!parsed || !parsed->is_object() || json_string(*parsed, "type") != "assistant") return std::nullopt;
    const auto message = parsed->find("message");
    if (message == parsed->end() || !message->is_object()) return std::nullopt;
    const auto usage = message->find("usage");
    if (usage == message->end() || !usage->is_object()) return std::nullopt;
    Line line;
    for (std::size_t i = 0; i < kTokenKeys.size(); ++i) line.tokens[i] = json_opt_number(*usage, kTokenKeys[i]);
    line.model = json_string(*message, "model");
    return line;
}

} // namespace

UsageDelta usage_delta(std::istream& transcript, std::size_t already_counted) {
    std::vector<Line> lines;
    std::string text;
    while (std::getline(transcript, text))
        if (auto line = parse_line(text)) lines.push_back(std::move(*line));

    UsageDelta out;
    out.count = lines.size();
    std::array<double, kTokenKeys.size()> sum{};
    bool any = false;
    std::string model;
    for (std::size_t n = std::min(already_counted, lines.size()); n < lines.size(); ++n) {
        for (std::size_t i = 0; i < kTokenKeys.size(); ++i) {
            if (!lines[n].tokens[i] || !std::isfinite(*lines[n].tokens[i])) continue;
            sum[i] += *lines[n].tokens[i];
            any = true;
        }
        if (!lines[n].model.empty()) model = lines[n].model;
    }
    if (!any) return out;
    Json usage = Json::object();
    for (std::size_t i = 0; i < kTokenKeys.size(); ++i) usage[kTokenKeys[i]] = static_cast<std::int64_t>(sum[i]);
    if (!model.empty()) usage["model"] = model;
    out.usage = std::move(usage);
    return out;
}

std::size_t read_cursor(const std::string& path) {
    const auto text = fs::read_file(path, 64);
    const auto value = text ? str::parse_int(str::trim(*text)) : std::nullopt;
    return value && *value > 0 ? static_cast<std::size_t>(*value) : 0;
}

bool write_cursor(const std::string& path, std::size_t count) { return fs::write_file_atomic(path, std::to_string(count)); }

} // namespace di::worker_home
