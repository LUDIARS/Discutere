#include "flow/web/routes_internal.hpp"
#include "flow/paper_review_enrich.hpp"

// ペーパーへの材料の追加 (外部の声の取り込み / 類似ゲームのメカニクス)。自由文の全体調整は受けない: 種類と名前だけを受け取る。
namespace di::flow::web {

namespace routes_detail {

namespace {

constexpr int kEnrichCrawlMaxItems = 100;

/** 今の議論で使う声の検索 (集め直した声 > 保存済みの声 > 外部の声検索)。 */
VoiceLookup current_lookup(const std::string& session_id, const FlowWebDeps& d) {
    {
        std::lock_guard lock(state().m);
        const auto it = state().voiceLookups.find(session_id);
        if (it != state().voiceLookups.end()) return it->second;
    }
    return session_voice_lookup(session_id, d.listExternalVoices);
}

/** 指定語で自動経路のソースを横断クロールして取り込む。1 つの失敗では止めない。 */
int crawl_for_paper(const std::string& query, const std::string& theme, const FlowWebDeps& d, const WarnFn& warn) {
    const auto& cfg = config::get_config().flow.autoCrawl;
    const auto youtube = resolve_youtube_api_key(d);
    auto core = d.openCore();
    int imported = 0;
    for (const auto& source : resolve_auto_crawl_sources(cfg.sources, youtube)) {
        try {
            CollectAndImportDeps c;
            c.core = core.get();
            c.theme = theme;
            c.slug = derive_slug(theme);
            c.workspaceId = d.workspaceId;
            c.spec.source = source;
            c.spec.query = query;
            c.maxItems = std::min(static_cast<int>(cfg.maxItems), kEnrichCrawlMaxItems);
            c.youtubeApiKey = youtube;
            c.collectors = d.collectors;
            c.importItems = d.importItems;
            c.warn = warn;
            imported += collect_and_import(c).imported;
        } catch (const std::exception& e) {
            warn(source + " のクロール失敗: " + e.what());
        }
    }
    if (core) core->close();
    return imported;
}

PaperIntentDeps intent_deps(const std::string& session_id, const PaperDraft& draft, const FlowWebDeps& d, const WarnFn& warn) {
    PaperIntentDeps out;
    out.theme = draft.theme;
    out.tags = draft.tags;
    out.gamesDir = d.gamesDir;
    out.llm = d.llm.get();
    out.warn = warn;
    if (!can_collect_external(draft.tags)) return out;
    out.listExternalVoices = current_lookup(session_id, d);
    if (d.openCore) out.crawl = [&d, theme = draft.theme, warn](const std::string& query) { return crawl_for_paper(query, theme, d, warn); };
    return out;
}

/** 類似ゲームの声を集め、以後の検索を「ゲームごとに同じ件数」のものへ差し替える。 */
std::vector<std::string> add_similar_game_voices(const std::string& session_id, const std::shared_ptr<WebPaperReview>& entry,
                                                 const PaperDraft& draft, const std::vector<std::string>& names, const FlowWebDeps& d) {
    CollectVoicesInput in;
    in.sessionId = session_id;
    in.theme = draft.theme;
    in.tags = draft.tags;
    in.gameTitle = draft.gameTitle.value_or("");
    {
        std::lock_guard lock(state().m);
        in.flow = entry->flow;
        for (const auto& n : names)
            if (std::find(entry->similarGames.begin(), entry->similarGames.end(), n) == entry->similarGames.end()) entry->similarGames.push_back(n);
        in.similarGames = entry->similarGames;
    }
    auto collected = collect_session_voices(in, d);
    if (collected.lookup) {
        std::lock_guard lock(state().m);
        state().voiceLookups[session_id] = collected.lookup;
    }
    return collected.reports;
}

/** 集めた声を議論で使えるように保存する。混ぜた検索が無ければ、取り込み直後の外部の声検索から取る。 */
void keep_collected_voices(const std::string& session_id, const PaperDraft& draft, const FlowWebDeps& d) {
    if (!can_collect_external(draft.tags)) return;
    VoiceLookup lookup = d.listExternalVoices;
    {
        std::lock_guard lock(state().m);
        const auto it = state().voiceLookups.find(session_id);
        if (it != state().voiceLookups.end()) lookup = it->second;
    }
    save_session_voices(session_id, draft.theme, lookup ? std::optional<VoiceLookup>(lookup) : std::nullopt);
}

} // namespace

http::Response handle_enrich(http::Request& req) {
    const auto web_deps = current_deps();
    if (!web_deps) return not_initialized();
    const std::string session_id = req.param("session");
    const Json body = read_body(req, kFlowSmallMaxBody);
    PaperReviewIntent intent;
    intent.kind = string_field(body, "kind");
    if (intent.kind != "voices" && intent.kind != "similar_games") return json_error("kind は voices か similar_games です", 400);
    intent.terms = parse_name_list(field(body, "terms"), kMaxSimilarGames);
    if (intent.kind == "similar_games" && intent.terms.empty()) return json_error("ゲーム名を入れてください", 400);
    intent.text = paper_review_intent_label(intent.kind) + (intent.terms.empty() ? "" : ": " + str::join(intent.terms, " / "));

    std::shared_ptr<WebPaperReview> entry;
    std::optional<PaperDraft> draft;
    {
        std::lock_guard lock(state().m);
        entry = find_entry_locked(session_id, true);
        if (!entry || !entry->ready || !entry->draft) return not_ready();
        draft = entry->draft;
    }
    if (intent.kind == "voices" && !can_collect_external(draft->tags))
        return json_error("機密/内部タグの議論では外部の声を参照しません", 400);

    const auto prefix = "[flow-web/paper " + session_id + "] ";
    const WarnFn warn = [prefix](const std::string& m) { log::warn(prefix + m); };
    std::vector<std::string> notices;
    if (intent.kind == "similar_games") notices = add_similar_game_voices(session_id, entry, *draft, intent.terms, *web_deps);
    const auto built = build_intent_instruction(intent, intent_deps(session_id, *draft, *web_deps, warn));
    keep_collected_voices(session_id, *draft, *web_deps);
    if (!built.notice.empty()) notices.push_back(built.notice);

    PaperEditResult edited;
    if (built.instruction) {
        ApplyPaperEditOpts opts;
        const auto& model = config::get_config().flow.paperReview.model;
        if (!model.empty()) opts.model = model;
        opts.warn = warn;
        edited = apply_paper_edit(*draft, *built.instruction, *web_deps->llm, opts);
        if (!edited.changeSummary.empty()) notices.push_back(edited.changeSummary);
    }

    std::lock_guard lock(state().m);
    const auto current = state().reviews.find(session_id);
    if (current == state().reviews.end() || current->second != entry || !entry->draft) return not_ready("ペーパーの編集は終わっています");
    if (edited.applied) {
        // 集めている間に人が編集していたら、その編集を上書きしない。
        if (entry->draft->bodyMd != draft->bodyMd) return json_error("処理中にペーパーが編集されました。もう一度実行してください", 409);
        commit_body_md_locked(session_id, *entry, edited.draft.bodyMd, edited.changeSummary, "llm-edit");
    }
    return http::Response::json(
        ok_with(paper_payload_locked(session_id, *entry->draft, entry.get()), {{"applied", edited.applied}, {"notices", notices}}));
}

} // namespace routes_detail
} // namespace di::flow::web
