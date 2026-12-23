#pragma once

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace di::integrations {

/** 経験エンジンの人格が持つ関心 1 つ (Histrio spec/feature/experience-opinion-engine.md §2.3)。 */
struct HistrioConcern {
    std::string id;
    double seek = 0;
    double guard = 0;
};

struct HistrioProfile {
    std::string patternId;
    std::string patternVersion;
    std::optional<std::string> tone;
    std::optional<std::string> source;
    /** 経験エンジンの人格だけに付く。人生脚本の人格と、古い Histrio では空。 */
    std::vector<HistrioConcern> concerns;
    double rigidity = 0;
    std::string concernVersion;
};

struct HistrioScriptPattern {
    std::string id;
    std::string version;
    std::string label;
    std::string healthy;
    std::string stress;
    /** 立場 5 軸 (support / act / engage / certainty / focus) の初期値。応答に無いか壊れていれば nullopt。 */
    std::optional<std::array<double, 5>> base;
    /** 話の特徴 (proposal / risk 等) → 立場 5 軸の変化。 */
    std::vector<std::pair<std::string, std::array<double, 5>>> reactions;
};

template <class T>
struct HistrioResult {
    std::optional<T> value;
    std::string error;
};

class HistrioClient {
public:
    static constexpr std::chrono::milliseconds kDeadline{1500};

    explicit HistrioClient(std::string base_url);
    bool enabled() const { return !base_url_.empty(); }
    HistrioResult<HistrioProfile> profile(std::string_view persona_id) const;
    HistrioResult<std::vector<HistrioScriptPattern>> script_patterns() const;

private:
    std::string base_url_;
};

} // namespace di::integrations
