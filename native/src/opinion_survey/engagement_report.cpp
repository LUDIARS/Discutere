// 二段階の評価の結果の JSON を、人が読む文書にする。
#include <cmath>
#include <map>

#include "base/strings.hpp"
#include "opinion_survey/engagement_runner.hpp"

namespace di::opinion_survey {
namespace {

std::string whole(double v) { return js_number_to_string(std::round(v) == 0 ? 0 : std::round(v)); }
std::string pct(double share) { return whole(share * 100) + "%"; }
std::string signed_points(double share) { return (std::round(share * 100) > 0 ? "+" : "") + whole(share * 100) + "pt"; }
std::string mood(double v) {
    const double r = std::round(v * 10) / 10;
    return (r > 0 ? "+" : "") + js_number_to_string(r == 0 ? 0 : r);
}
std::string cell(std::string_view raw) { return str::replace_all(str::collapse_whitespace(raw), "|", "/"); }

std::string factors_text(const Json& candidate, int side) {
    std::string out;
    int shown = 0;
    for (const auto& f : json_array(candidate, "factors")) {
        if (json_int(f, "side") != side || shown >= 3) continue;
        out += (shown++ ? "、" : "") + json_string(f, "label") + " (" + pct(json_number(f, "share")) + ")";
    }
    return out.empty() ? "目立つものなし" : cell(out);
}

std::string score(const Json& summary, double strong_at, const char* empty) {
    return summary.is_object() ? whole(json_number(summary, "mean")) + " 点、" + whole(strong_at) + " 点以上 " + pct(json_number(summary, "strongShare")) : std::string(empty);
}

std::string pair_table(const Json& pairs, const std::map<std::string, std::string>& names, const char* what) {
    std::string out = std::string("| 組 | ") + what + " | 左を好む | 同じくらい | 右を好む | 右 − 左 (幅) | 平均点 (左 / 右) |\n|---|---|---|---|---|---|---|\n";
    for (const auto& p : pairs) {
        const auto& net = json_object(p, "net");
        out += "| " + cell(names.at(json_string(p, "a"))) + " / " + cell(names.at(json_string(p, "b"))) + " | " + cell(json_string(p, "leanLabel")) + " | " +
               pct(json_number(p, "preferA")) + " | " + pct(json_number(p, "tie")) + " | " + pct(json_number(p, "preferB")) + " | " +
               signed_points(json_number(net, "mid")) + " (" + signed_points(json_number(net, "lo")) + "〜" + signed_points(json_number(net, "hi")) + ") | " +
               whole(json_number(p, "meanA")) + " / " + whole(json_number(p, "meanB")) + " |\n";
    }
    return out;
}

} // namespace

std::string engagement_report(const std::string& topic, const Json& result) {
    const auto people = json_number(result, "people");
    const auto& candidates = json_array(result, "candidates");
    const auto& selection = json_object(result, "selection");
    const auto& cost = json_object(result, "cost");
    const bool covers = json_bool(selection, "coversPanel");
    const bool staged = json_string(result, "mode") == "two_stage";
    const double strong_at = json_number(selection, "strongAt");
    std::map<std::string, std::string> names;
    for (const auto& c : candidates) names[json_string(c, "id")] = json_string(c, "label");

    std::string out = "# " + topic + "\n\n**仮想人格 " + whole(people) +
                      " 体の計算で、実際の遊び手の答えではない。** 画面・コンセプト・仕様の文を読んだ予測で、遊んだ記録ではない。点・係数・線引きは実際の数字と照合していない。\n"
                      "割合は、すべて仮想人格のうちの割合。点は好みの強さで、買う確率でも続ける確率でもない。\n";

    if (const auto& pairs = json_array(result, "deepPairs"); !pairs.empty()) {
        out += "\n## 仕様まで読んだときに、どちらを好む側が多いか\n\n";
        out += !staged ? "全員に両方を評価させ、同じ人がどちらを好むかを数えた。候補ごとの平均点の高低では決めていない。\n\n"
               : covers ? "同じ人に両方を評価させ、選ばれなかった層は無作為に抜いた人で元の構成に戻した。候補ごとの平均点の高低では決めていない。\n\n"
                      : "**どれかの候補に初見で興味を持った人だけの答え。** 選ばれなかった層を抜き取っていないので、全員の多数派としては読まない。\n\n";
        out += pair_table(pairs, names, "多い側") + "\n幅は、人格の型 (経験) を入れ替えて数え直した 5〜95%。±20pt に届かないか、幅が 0 をまたげば「はっきりしない」。\n";
    }
    if (const auto& pairs = json_array(result, "firstPairs"); !pairs.empty())
        out += "\n## 初見だけなら、どちらを好む側が多いか\n\n" + pair_table(pairs, names, "多い側") +
               "\n初見の点と、仕様まで読んだ点は別の物差しなので、引き算して「改善した」とは読まない。\n";

    out += "\n## 初見 (全員。画面とコンセプトだけ)\n\n| 候補 | 初見 Affinity の平均 | 不確かさ | 魅力 | 阻害 |\n|---|---|---|---|---|\n";
    for (const auto& c : candidates)
        out += "| " + cell(json_string(c, "label")) + " | " + score(json_object(c, "first"), strong_at, "") + " | ±" + whole(json_number(c, "firstHalfWidth")) + " 点 | " +
               factors_text(c, 1) + " | " + factors_text(c, -1) + " |\n";
    out += "\n魅力と阻害は、それがいちばん効いた人の割合。\n";

    out += std::string("\n## 深い分析 (仕様まで)\n\n| 候補 | 初見で強く好んだ人 | ") + (staged ? "全員の推定" : "全員") + " | 初見では強く好まないが、仕様で強く好む人" +
           (staged ? " (抜き取りからの推定)" : "") + " |\n|---|---|---|---|\n";
    for (const auto& c : candidates) {
        const auto hidden = json_opt_number(c, "hiddenKeen");
        const auto& keen = c.contains("deepOfKeen") ? c["deepOfKeen"] : Json(nullptr);
        const auto& all = c.contains("deepOfAll") ? c["deepOfAll"] : Json(nullptr);
        out += "| " + cell(json_string(c, "label")) + " | " + score(keen, strong_at, "出せない (該当者がいないか、仕様の場面が足りない)") + " | " +
               score(all, strong_at, covers ? "出せない (仕様の場面が足りない)" : "出せない (選ばれなかった層を抜き取っていない)") + " | " +
               (hidden ? pct(*hidden) : std::string("出せない")) + " |\n";
    }
    out += "\n「初見で強く好んだ人」の点を、全員の熱中度として読まない。\n";

    for (const auto& c : candidates) {
        const auto version = json_string(c, "specVersion");
        out += "\n### " + json_string(c, "label") + (version.empty() ? "" : " (仕様の版: " + version + ")") + "\n\n";
        const auto& curve = json_array(c, "curve");
        if (curve.empty()) {
            out += "初見で強く好んだ人がいないので、感情曲線は出していない。\n";
        } else {
            out += "初見で強く好んだ人の感情曲線 (気分は -1〜+1)。\n\n| 局面 | 場面 | 気分 | 多い感情 | 離れそうな人 | 仕様の文 |\n|---|---|---|---|---|---|\n";
            for (const auto& e : curve)
                out += "| " + cell(json_string(e, "phaseLabel")) + " | " + cell(json_string(e, "title")) + (json_bool(e, "repeats") ? " (繰り返し)" : "") + " | " +
                       mood(json_number(e, "mood")) + " | " + json_string(e, "emotionLabel") + " (" + pct(json_number(e, "emotionShare")) + ") | " +
                       pct(json_number(e, "leaveShare")) + " | " + cell(json_string(e, "quote")) + " |\n";
            if (const auto& liking = json_object(c, "liking"); !liking.empty())
                out += "\n同じ問い「この作品をどれくらい好きか」(-1〜+1) は、仕様を読む前 " + mood(json_number(liking, "before")) + " → 読んだ後 " +
                       mood(json_number(liking, "after")) + "。\n";
        }
        std::string missing;
        for (const auto& m : json_array(c, "missing")) missing += (missing.empty() ? "" : "、") + m.get<std::string>();
        if (!missing.empty()) out += "\n仕様に書かれていなかった局面: " + missing + "。点には入れていない。\n";
        if (const auto& examples = json_array(c, "examples"); !examples.empty()) {
            out += "\n受け取り方の例 (初見で強く好んだ人から、深い分析の点の 上・中・下):\n\n";
            for (const auto& e : examples) {
                const auto scene = [&](const char* key, const char* lead) {
                    const auto title = json_string(e, key);
                    return title.empty() ? std::string() : std::string(lead) + "「" + title + "」。";
                };
                out += "- " + json_string(e, "cares") + "を気にする人 (" + json_string(e, "script") + "): 初見 " + whole(json_number(e, "first")) + " 点、深い分析 " +
                       whole(json_number(e, "engagement")) + " 点。" + scene("peak", "いちばん楽しいのは") + scene("leave", "離れそうなのは") +
                       scene("recover", "持ち直すのは") + "\n";
            }
        }
    }

    if (const auto& rows = json_array(result, "conditions"); !rows.empty()) {
        out += "\n## 初見のみ・二段階にすると何を落とすか (全員を深く分析した場合との比べ)\n\n| 条件 | 深く分析した人 | 人格 × 項目 | 強く好む人の取りこぼし |";
        for (const auto& p : json_array(rows.front(), "pairs")) out += " " + cell(names.at(json_string(p, "a"))) + " / " + cell(names.at(json_string(p, "b"))) + " |";
        out += "\n|---|---|---|---|";
        for (std::size_t i = 0; i < json_array(rows.front(), "pairs").size(); ++i) out += "---|";
        out += "\n";
        for (const auto& row : rows) {
            const auto& c = json_object(row, "cost");
            const auto keen = json_number(row, "keen"), missed = json_number(row, "missedKeen");
            out += "| " + json_string(row, "label") + " | " + whole(json_number(c, "deepPeople")) + " | " + whole(json_number(c, "pairs")) + " | " +
                   (keen > 0 ? whole(missed) + " / " + whole(keen) + " 人" : std::string("強く好む人がいない")) + " |";
            for (const auto& p : json_array(row, "pairs")) {
                const auto net = json_opt_number(p, "net");
                out += " " + cell(json_string(p, "leanLabel")) + (net ? " (" + signed_points(*net) + ")" : "") + " |";
            }
            out += "\n";
        }
        out += "\nこの報告の点は「" + json_string(result, "modeLabel") + "」のもの。比べる相手も同じ計算の「全員 深く分析」で、実際の遊び手の答えではない。取りこぼしは、全員を深く分析したときに強く好んだ人のうち、"
               "初見のみでは " + whole(json_number(selection, "threshold")) + " 点に届かなかった人、二段階では選抜 (強い・不確か) に入らなかった人の数 "
               "(抜き取りで偶然入った人も取りこぼしに数える)。\n";
        const auto& two = rows.back();
        if (const auto keen = json_number(two, "keen"); keen > 0) {
            const double missed = json_number(two, "missedKeen") / keen;
            out += "\n二段階の取りこぼしは " + pct(missed) + "。計画書の暫定の線 (" + pct(MAX_MISSED_KEEN) + " 以下) に" +
                   (missed <= MAX_MISSED_KEEN ? "収まっている" : "収まっていない。多数派の割合は抜き取りで戻せるが、一人ひとりは拾えていない") + "。\n";
        }
    }

    const auto& evaluator = json_object(result, "evaluator");
    const auto& llm = json_object(result, "llm");
    const auto& strata = json_array(selection, "strata");
    out += "\n## どう出したか\n\n- ";
    if (!staged) out += "深く分析した人: 全員 (" + whole(json_number(cost, "deepPeople")) + " 人)。初見の点では絞っていない";
    else out += "選抜: 初見 " + whole(json_number(selection, "threshold")) + " 点以上 " + whole(json_number(selection, "strong")) + " 人、不確かで見逃しそうな " +
           whole(json_number(selection, "uncertain")) + " 人、残りからの抜き取り " + whole(json_number(selection, "audited")) + " 人";
    if (staged && strata.size() == 2)
        out += " (中くらい " + whole(json_number(strata[0], "sampled")) + " / " + whole(json_number(strata[0], "people")) + "、低い " +
               whole(json_number(strata[1], "sampled")) + " / " + whole(json_number(strata[1], "people")) + ")";
    if (staged) out += "。深く分析したのは " + whole(json_number(cost, "deepPeople")) + " / " + whole(people) + " 人";
    out += "。\n- 賛否の計算: " +
           (json_string(evaluator, "source") == "histrio" ? std::string("Histrio の経験エンジン") : "Histrio の経験エンジンの写し (" + json_string(evaluator, "note") + ")") +
           "。関心の版 " + json_string(evaluator, "catalog") + "。\n- LLM: " + whole(json_number(llm, "calls")) + " 回 (資料の読み取りだけ。人数を増やしても増えない)";
    if (const auto model = json_string(llm, "model"); !model.empty()) out += "、モデル " + model;
    out += "。\n- 計算の版 " + json_string(result, "engineVersion") + "、seed " + json_string(result, "seed") +
           "。\n- 人格の型の一覧は、遊び手の人口の標本ではない。人生脚本と経験の組をすべて同じ重みで数えている。\n";
    return out;
}

} // namespace di::opinion_survey
