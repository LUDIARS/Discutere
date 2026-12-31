#include "flow/dialectic/synthesis.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>

#include "base/strings.hpp"
#include "flow/dialectic/ground_state.hpp"
#include "flow/dialectic/toulmin.hpp"

namespace di::flow::dialectic {

std::string synthesis_template_for(const TensionType& type) {
    if (type == "values")
        return std::string("これは価値対立です。上位価値の発見、または適用条件の分割 (「コア層には X、ライト層には Y」") +
               "のように、どちらの価値も条件付きで生かす分割) で統合してください。";
    if (type == "means")
        return std::string("これは手段対立です (目標は共有)。共通目標を再確認した上で、両者の手段の合成・段階化") +
               " (まず A で始めて条件を満たしたら B へ、など) で統合してください。";
    if (type == "tradeoff")
        return std::string("これはトレードオフです。二者択一に見える 2 変数をパラメータ化し、両方を部分的に満たす") +
               "非線形の第 3 案 (構造を変えることでトレードオフ自体を無効化する案) を出してください。";
    if (type == "facts") return "対立する主張を条件分割で統合してください。";
    return "";
}

namespace {

std::string render_position_for_synthesis(const std::string& label, const PositionRecord& p) {
    std::vector<std::string> usable;
    std::vector<std::string> unusable;
    for (const auto& g : p.grounds) {
        const std::string line = "  - [" + g.id + "] (" + ground_state_label(g.state) + ") " + g.text;
        (is_standing_ground(g.state) ? usable : unusable).push_back(line);
    }
    const std::string values = str::join(p.values, " / ");
    const std::string ex = render_exceptions(p);
    std::string out = label + " (" + p.stance + "): " + p.claim + "\n  限定: " + render_qualifier(p) + (ex.empty() ? "" : "\n  " + ex) +
                      "\n  残った根拠 (保存の対象):\n" +
                      (usable.empty() ? std::string("  - (なし)") : str::join(usable, "\n"));
    if (!unusable.empty()) out += "\n  崩れた・未決の根拠 (前提に使わない。preserves に入れない):\n" + str::join(unusable, "\n");
    return out + "\n  価値前提: " + (values.empty() ? "(なし)" : values);
}

std::vector<std::string> coerce_id_array(const Json& v, const std::set<std::string>& valid) {
    std::vector<std::string> out;
    if (!v.is_array()) return out;
    for (const auto& s : v) {
        if (!s.is_string()) continue;
        auto t = str::trim(s.get<std::string>());
        if (!t.empty() && valid.count(t)) out.push_back(std::move(t));
    }
    return out;
}

const Json& field(const Json& o, const char* key) {
    static const Json kNull;
    if (!o.is_object()) return kNull;
    auto it = o.find(key);
    return it == o.end() ? kNull : *it;
}

bool contains_ci_ascii(const std::string& s, std::string_view needle) {
    return str::contains(str::to_lower_ascii(s), needle);
}

} // namespace

std::string build_synthesis_prompt(const BuildSynthesisPromptArgs& args) {
    std::string feedback;
    if (args.missingFeedback && !args.missingFeedback->empty()) {
        std::vector<std::string> lines;
        for (const auto& m : *args.missingFeedback) lines.push_back("- " + m);
        feedback = "\n# 前回候補への批准フィードバック (これらの根拠が保存されておらず reject された)\n" + str::join(lines, "\n") +
                   "\n前回候補の言い換えは禁止です。欠けていた根拠を、どの条件・対象・検証方法で保存したかが分かる形に修正してください。\n";
    }
    if (args.rejectReasons && !args.rejectReasons->empty()) {
        std::vector<std::string> lines;
        for (const auto& m : *args.rejectReasons) lines.push_back("- " + m);
        feedback += "# 前回候補を拒否した理由\n" + str::join(lines, "\n") + "\n";
    }
    return "# 論点\n" + args.issueTitle + "\n\n" + "# 対立する Position (根拠は [id] で指す)\n" +
           render_position_for_synthesis("A", args.positionA) + "\n\n" + render_position_for_synthesis("B", args.positionB) +
           "\n\n" + "# 指示\n" + synthesis_template_for(args.tension.type) + "\n" + feedback +
           "\n止揚 (aufheben) の 3 要件をデータで示してください:\n" +
           "- preserves: 各陣営から何を保存したか (「残った根拠」の id で指す。両陣営から挙げる。崩れた・未決の根拠は挙げない)\n" +
           "- negates: 何を放棄させたか (根拠 id)\n" +
           "- elevates: 導入した新しい枠 (上位目標 / 条件分割 / 再定義)。単なる「両方やる」は不可\n\n" +
           "text には、保存した根拠がどう両立するかを短く含める。既存案の反復や「状況に応じて両方」は不可。\n\n" +
           "次の JSON 1 個だけを返してください (前後に説明やコードフェンスを付けない):\n" +
           "{\"text\": \"<統合案の口語 1〜3 文>\", \"preserves\": [\"<根拠id>\"], \"negates\": [\"<根拠id>\"], " +
           "\"elevates\": \"<新しい枠の説明 1 文>\"}";
}

GeneratedSynthesis generate_synthesis(persona_engine::LLMClient& llm, const GenerateSynthesisArgs& args) {
    std::set<std::string> valid;
    std::set<std::string> unusable;
    for (const auto* p : {&args.positionA, &args.positionB})
        for (const auto& g : p->grounds) (is_standing_ground(g.state) ? valid : unusable).insert(g.id);
    persona_engine::LLMInvokeArgs call;
    call.system = args.paperSystem;
    call.prompt = build_synthesis_prompt(args);
    if (args.model && !args.model->empty()) call.model = *args.model;
    const auto result = llm.invoke(call);
    if (!result.ok) {
        if (args.warn) args.warn("Synthesis 生成 LLM エラー: " + result.error + " — 空候補で degrade (折衷扱い)");
        return {args.positionA.claim + " と " + args.positionB.claim + " の統合案は生成できませんでした", {}, {}, std::nullopt, true, {}};
    }
    const auto obj = extract_json_object(result.text);
    const Json& text = obj ? field(*obj, "text") : field(Json(), "text");
    if (!obj || !text.is_string() || str::trim(text.get<std::string>()).empty()) {
        if (args.warn) args.warn("Synthesis 生成 JSON パース失敗 — 全文を折衷候補として受理 (degrade)");
        return {str::trim(result.text), {}, {}, std::nullopt, true, {}};
    }
    const Json& elev = field(*obj, "elevates");
    std::optional<std::string> elevates;
    if (elev.is_string() && !str::trim(elev.get<std::string>()).empty()) elevates = str::trim(elev.get<std::string>());
    std::set<std::string> any = valid;
    any.insert(unusable.begin(), unusable.end());
    GeneratedSynthesis out{str::trim(text.get<std::string>()), coerce_id_array(field(*obj, "preserves"), valid),
                           coerce_id_array(field(*obj, "negates"), any), elevates, false, {}};
    for (const auto& id : coerce_id_array(field(*obj, "preserves"), unusable))
        if (std::find(out.unusablePreserves.begin(), out.unusablePreserves.end(), id) == out.unusablePreserves.end())
            out.unusablePreserves.push_back(id);
    // 重複を除く (同じ id を 2 回挙げて保存を水増しさせない)。
    std::vector<std::string> unique;
    for (const auto& id : out.preserves)
        if (std::find(unique.begin(), unique.end(), id) == unique.end()) unique.push_back(id);
    out.preserves = std::move(unique);
    return out;
}

std::string elevation_gate(persona_engine::LLMClient& llm, const std::optional<std::string>& elevates,
                           const std::optional<std::string>& model, const WarnFn& warn) {
    if (!elevates || str::trim(*elevates).empty()) return "compromise";
    // 「両方やる」系の言い回し (/両方(と|や|を)?/, /どちらも(やる|行う|採用)/, /both/i)。短文はコードで折衷判定。
    const std::string& e = *elevates;
    const bool both = str::contains(e, "両方") || str::contains(e, "どちらもやる") || str::contains(e, "どちらも行う") ||
                      str::contains(e, "どちらも採用") || contains_ci_ascii(e, "both");
    if (both && str::js_length(e) < 20) return "compromise";

    persona_engine::LLMInvokeArgs call;
    call.promptCache = false;  // 一度きりの判定 (キャッシュ書き込みは割高、claude-context-fork.md §6)
    call.prompt = "統合案の「新しい枠」の記述です:\n\"" + e + "\"\n\n" +
                  "これは (a) 上位目標の発見・適用条件の分割・問題の再定義など**新しい枠の導入**か、" +
                  "(b) 実質「両方やる」「折半する」でしかない**折衷**か。\n" +
                  "aufheben (新しい枠) / compromise (折衷) のどちらか 1 語のみで答えてください。迷ったら compromise。";
    if (model && !model->empty()) call.model = *model;
    call.maxTokens = 50;
    const auto result = llm.invoke(call);
    if (!result.ok) {
        if (warn) warn("elevation ゲート LLM エラー: " + result.error + " — compromise に倒す (degrade)");
        return "compromise";
    }
    const std::string t = str::to_lower(result.text);
    const auto ia = t.find("aufheben");
    const auto ic = t.find("compromise");
    if (ia != std::string::npos && (ic == std::string::npos || ia < ic)) return "aufheben";
    if (ic != std::string::npos) return "compromise";
    if (warn) warn("elevation ゲート ラベル不明: \"" + str::js_slice(result.text, 0, 60) + "\" — compromise に倒す (degrade)");
    return "compromise";
}

std::string build_ratify_prompt(const BuildRatifyPromptArgs& args) {
    const auto& position = args.position;
    std::vector<std::string> ids;
    std::vector<std::string> list;
    for (const auto& g : position.grounds) {
        if (!is_standing_ground(g.state)) continue;
        ids.push_back(g.id);
        list.push_back("- [" + g.id + "] " + g.text);
    }
    const std::string preserves = str::join(args.preserves, ", ");
    const std::string issue_section = args.issueTitle.empty() ? std::string() : "# 論点\n" + args.issueTitle + "\n\n";
    return "あなたは議論ペルソナ「" + args.personaName + "」。この議論でのあなたの立場は " + position.stance + "、" +
           "主張は「" + position.claim + "」です。\n\n" + issue_section +
           "# あなたの主張の根拠 (議論で崩れずに残ったもの)\n" + str::join(list, "\n") + "\n\n" +
           "# 提示された統合案\n" + args.synthesisText + "\n" +
           ((args.elevates && !args.elevates->empty()) ? "新しい枠: " + *args.elevates + "\n" : "") +
           "(統合案が保存を主張する根拠: [" + (preserves.empty() ? "なし" : preserves) + "])\n\n" +
           "# チェックリスト (敵対的批准 — 甘い受諾をしない)\n" + "あなたの主張の根拠は [" + str::join(ids, ", ") + "] だった。" +
           "この統合案で**実際に保存されているもの**を ID で挙げよ。" +
           "保存が確認できた根拠が過半数に満たなければ reject し、欠けているものを指摘せよ。" +
           "また、論点の問いに正面から答えているか (判定基準を別の問いにすり替えていないか) も確かめ、すり替えがあれば reject せよ。" +
           "**デフォルトは reject** — 保存と問いへの適合を自分で確認できたときだけ accept せよ。\n\n" + "次の JSON 1 個だけを返してください:\n" +
           "{\"verdict\": \"accept\" | \"reject\", \"preservedIds\": [\"<確認できた根拠id>\"], " +
           "\"missing\": [\"<欠けている根拠id>\"], \"reason\": \"<一言>\"}";
}

RatificationEntry ratify_synthesis(persona_engine::LLMClient& llm, const RatifyArgs& args) {
    const auto& position = args.position;
    // 批准の対象は崩れずに残った根拠だけ (v2 P3。崩れた・未決の根拠の保存を求めない)。
    std::vector<std::string> own_ids;  // Set の挿入順
    for (const auto& g : position.grounds)
        if (is_standing_ground(g.state) && std::find(own_ids.begin(), own_ids.end(), g.id) == own_ids.end()) own_ids.push_back(g.id);
    auto is_own = [&](const std::string& id) { return std::find(own_ids.begin(), own_ids.end(), id) != own_ids.end(); };
    auto reject_default = [&](const std::string& reason) { return RatificationEntry{position.id, "reject", {}, own_ids, reason}; };

    if (own_ids.empty()) {
        if (args.warn) args.warn("批准 (" + position.stance + "): 崩れずに残った根拠が無い — 止揚の批准はできない (reject)");
        return reject_default("崩れずに残った根拠が無い");
    }
    persona_engine::LLMInvokeArgs call;
    call.promptCache = false;  // 一度きりの判定 (キャッシュ書き込みは割高、claude-context-fork.md §6)
    call.prompt = build_ratify_prompt(args);
    if (args.model && !args.model->empty()) call.model = *args.model;
    const auto result = llm.invoke(call);
    if (!result.ok) {
        if (args.warn) args.warn("批准 LLM エラー (" + position.stance + "): " + result.error + " — reject デフォルト");
        return reject_default("批准 LLM 障害 (" + result.error + ")");
    }
    const auto obj = extract_json_object(result.text);
    if (!obj) {
        if (args.warn) args.warn("批准 JSON パース失敗 (" + position.stance + ") — reject デフォルト");
        return reject_default("批准応答を解析できず reject (デフォルト)");
    }
    auto own_list = [&](const Json& v) {
        std::vector<std::string> out;
        for (const auto& s : v)
            if (s.is_string()) {
                auto t = str::trim(s.get<std::string>());
                if (is_own(t) && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(std::move(t));
            }
        return out;
    };
    const Json& p = field(*obj, "preservedIds");
    const std::vector<std::string> preserved = p.is_array() ? own_list(p) : std::vector<std::string>{};
    const Json& m = field(*obj, "missing");
    std::vector<std::string> missing;
    if (m.is_array()) missing = own_list(m);
    else
        for (const auto& id : own_ids)
            if (std::find(preserved.begin(), preserved.end(), id) == preserved.end()) missing.push_back(id);
    const Json& r = field(*obj, "reason");
    const std::string reason = r.is_string() ? r.get<std::string>() : "";

    // 機械検証: 過半数保存が確認できたときのみ accept が有効。
    const bool majority = static_cast<double>(preserved.size()) > static_cast<double>(own_ids.size()) / 2;
    const Json& v = field(*obj, "verdict");
    const bool said_accept = v.is_string() && v.get<std::string>() == "accept";
    if (said_accept && !majority && args.warn)
        args.warn("批准 (" + position.stance + "): verdict=accept だが保存確認 " + std::to_string(preserved.size()) + "/" +
                  std::to_string(own_ids.size()) + " は過半数未満 — コードが reject に矯正");
    return {position.id, said_accept && majority ? "accept" : "reject", preserved, missing, reason};
}

SynthesisOutcome run_synthesis_loop(const SynthesisLoopArgs& args) {
    if (!args.genLlm || !args.gateLlm || !args.ratifyLlm) throw std::invalid_argument("synthesis loop needs gen/gate/ratify LLMs");
    auto name_of = [&](const PositionRecord& p) {
        auto it = args.personaNames.find(p.personaId);
        return it == args.personaNames.end() ? p.personaId : it->second;
    };
    std::optional<std::string> record_id;
    std::vector<std::string> missing_feedback;
    std::vector<std::string> reject_reasons;
    SynthesisRecord last;

    for (int revision = 0; revision <= MAX_REVISIONS; ++revision) {
        GenerateSynthesisArgs gen;
        gen.issueTitle = args.issueTitle;
        gen.tension = args.tension;
        gen.positionA = args.positionA;
        gen.positionB = args.positionB;
        if (!missing_feedback.empty()) gen.missingFeedback = missing_feedback;
        gen.paperSystem = args.paperSystem;
        gen.model = args.mainModel;
        gen.warn = args.warn;
        if (!reject_reasons.empty()) gen.rejectReasons = reject_reasons;
        const auto candidate = generate_synthesis(*args.genLlm, gen);
        // 崩れた・未決の根拠を保存すると言った候補は止揚にしない (折衷ゲートを呼ばない)。
        if (!candidate.unusablePreserves.empty() && args.warn)
            args.warn("Synthesis 候補が崩れた・未決の根拠 [" + str::join(candidate.unusablePreserves, ", ") + "] を保存に挙げた — 折衷扱い");
        const std::string kind = candidate.unusablePreserves.empty()
                                     ? elevation_gate(*args.gateLlm, candidate.elevates, args.gateModel ? args.gateModel : args.judgeModel, args.warn)
                                     : std::string("compromise");

        std::vector<RatificationEntry> ratifications;
        for (const PositionRecord* position : {&args.positionA, &args.positionB}) {
            RatifyArgs ra;
            ra.position = *position;
            ra.personaName = name_of(*position);
            ra.synthesisText = candidate.text;
            ra.preserves = candidate.preserves;
            ra.elevates = candidate.elevates;
            ra.issueTitle = args.issueTitle;
            ra.model = args.judgeModel;
            ra.warn = args.warn;
            ratifications.push_back(ratify_synthesis(*args.ratifyLlm, ra));
        }
        const bool all_accepted =
            std::all_of(ratifications.begin(), ratifications.end(), [](const auto& r) { return r.verdict == "accept"; });
        const std::string status = all_accepted ? "ratified" : (revision < MAX_REVISIONS ? "revising" : "rejected");

        SynthesisRecord snapshot;
        snapshot.tensionId = args.tension.id;
        snapshot.preserves = candidate.preserves;
        snapshot.negates = candidate.negates;
        snapshot.elevates = candidate.elevates;
        snapshot.kind = kind;
        snapshot.text = candidate.text;
        snapshot.ratification = ratifications;
        snapshot.status = status;
        snapshot.revision = revision;
        if (!record_id) {
            last = insert_synthesis(snapshot);
            record_id = last.id;
        } else {
            update_synthesis(*record_id, snapshot);
            snapshot.id = *record_id;
            last = snapshot;
        }
        if (all_accepted) return {last, kind == "aufheben" ? "synthesized" : "compromised"};

        missing_feedback.clear();
        reject_reasons.clear();
        for (const auto& r : ratifications)
            if (r.verdict == "reject") {
                missing_feedback.insert(missing_feedback.end(), r.missing.begin(), r.missing.end());
                if (!str::trim(r.reason).empty()) reject_reasons.push_back(str::trim(r.reason));
            }
        if (args.warn)
            args.warn("Synthesis 批准 reject (revision " + std::to_string(revision) + "/" + std::to_string(MAX_REVISIONS) +
                      "): 欠落根拠 [" + str::join(missing_feedback, ", ") + "]" +
                      (revision < MAX_REVISIONS ? " — 修正ループへ" : " — 打ち切り (agreed_disagree)"));
    }
    // MAX_REVISIONS を使い切って批准不成立 → 合意不能として記録 (握り潰さない)。
    return {last, "agreed_disagree"};
}

} // namespace di::flow::dialectic
