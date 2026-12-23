#include "flow/web/routes_internal.hpp"
#include "flow/paper_review_enrich.hpp"

// 議論/改善の準備で集めるユーザーの声 (Steam / Voluptas + 類似ゲーム、spec/feature/flow/user-voices.md)。
namespace di::flow::web {

namespace routes_detail {

namespace {
/** 類似ゲーム名の長さの上限 (UTF-16 単位)。「」で囲んだ名前の上限と同じ。 */
constexpr std::size_t kMaxGameNameLength = 40;

/** 区切り (改行・カンマ・読点) をすべて改行にし、「」『』を外す。 */
std::string normalize_name_list(std::string text) {
    for (const char* mark : {",", "，", "、", "「", "」", "『", "』"}) text = str::replace_all(text, mark, "\n");
    return text;
}
} // namespace

std::vector<std::string> parse_name_list(const Json* raw, std::size_t limit) {
    std::vector<std::string> parts;
    if (raw && raw->is_string()) parts = str::split(normalize_name_list(raw->get<std::string>()), "\n");
    else if (raw && raw->is_array())
        for (const auto& v : *raw)
            if (v.is_string()) parts.push_back(v.get<std::string>());
    std::vector<std::string> out;
    for (const auto& part : parts) {
        const std::string name = str::trim(part);
        if (name.empty() || str::js_length(name) > kMaxGameNameLength) continue;
        if (std::find(out.begin(), out.end(), name) != out.end()) continue;
        out.push_back(name);
        if (out.size() >= limit) break;
    }
    return out;
}

CollectedVoices collect_session_voices(const CollectVoicesInput& input, const FlowWebDeps& d) {
    CollectedVoices out;
    // 機密/内部は Steam / Voluptas の声も集めない。
    if (!can_collect_external(input.tags)) return out;
    const std::string prefix = "[flow-web/user-voices " + input.sessionId + "] ";
    try {
        user_voices::PrepareUserVoicesArgs args;
        const bool named = !input.gameTitle.empty() && input.theme.find(input.gameTitle) == std::string::npos;
        args.theme = named ? "「" + input.gameTitle + "」 " + input.theme : input.theme;
        // 企画 (discussion) の議題は既存のゲームではないので、類似ゲームだけを集める。
        args.includeThemeGame = input.flow != "discussion";
        args.similarGames = input.similarGames;
        args.youtubeApiKey = resolve_youtube_api_key(d);
        args.openCore = d.openCore;
        args.workspaceId = d.workspaceId;
        args.baseLookup = d.listExternalVoices;
        args.log = [prefix](const std::string& m) { log::info(prefix + m); };
        args.warn = [prefix](const std::string& m) { log::warn(prefix + m); };
        const auto prepared = d.prepareUserVoices ? d.prepareUserVoices(args) : user_voices::prepare_user_voices(args);
        out.lookup = prepared.lookup;
        for (const auto& r : prepared.reports) out.reports.push_back(user_voices::describe_voice_report(r));
    } catch (const std::exception& e) {
        log::warn(prefix + "収集失敗 (既存の外部の声で継続): " + e.what());
    }
    return out;
}

} // namespace routes_detail
} // namespace di::flow::web
