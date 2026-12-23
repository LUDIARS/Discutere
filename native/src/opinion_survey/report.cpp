// 結果の JSON を人が読む文書にする (画面の「書き出し」と CLI が使う)。
#include <cmath>

#include "base/strings.hpp"
#include "opinion_survey/runner.hpp"

namespace di::opinion_survey {
namespace {

std::string pct(double share) { return js_number_to_string(std::round(share * 100)) + "%"; }
std::string points(double share) {
    const double v = std::round(share * 100);
    return (v > 0 ? "+" : "") + js_number_to_string(v == 0 ? 0 : v) + "pt";
}
std::string range(const Json& interval, bool as_points = false) {
    const auto show = [&](const char* key) { return as_points ? points(json_number(interval, key)) : pct(json_number(interval, key)); };
    return show("mid") + " (" + show("lo") + "〜" + show("hi") + ")";
}
/** 向きがはっきりした層だけを並べる。言えない層は出さない。 */
std::string clear_segments(const Json& item) {
    std::string out;
    for (const auto& s : json_array(item, "bySegment"))
        if (json_bool(s, "clear")) out += (out.empty() ? "" : "、") + json_string(s, "label") + " " + points(json_number(json_object(s, "value"), "mid"));
    return out.empty() ? "はっきりした層なし" : out;
}
std::string cell(std::string_view raw) { return str::replace_all(str::collapse_whitespace(raw), "|", "/"); }

std::string chasm_text(const Json& policy) {
    const auto state = json_string(policy, "chasm");
    const auto& d = json_object(policy, "diffusion");
    if (state == "yes") {
        std::string out = "あり。" + pct(json_number(d, "reach")) + "で止まる";
        if (const auto tipping = json_opt_number(d, "tipping")) out += "。" + pct(*tipping) + "まで後押しできれば " + pct(json_number(d, "ceiling")) + "まで広がる";
        return out;
    }
    if (state == "no") return "なし (" + json_string(policy, "shapeLabel") + ")";
    return "判定不能 (やり直しの " + pct(json_number(policy, "chasmShare")) + "で出た)";
}

} // namespace

std::string survey_report(const std::string& topic, const Json& result) {
    std::string out = "# " + topic + "\n\n擬似回答者 " + js_number_to_string(json_number(result, "respondents")) +
                      " 人の意見分析。括弧内は、前提を揺らしてやり直したときの 5〜95% の幅。\n";
    const bool checked = json_number(result, "holdoutVoices") > 0;
    if (!checked) out += "\n**実際の感想との照合はまだしていない。** 以下はすべて仮説として読む。\n";

    out += "\n## 施策への賛否\n\n| 施策 | 賛成 | 反対 | 強い反対 | 厳しめ〜甘め | 型 | キャズム |\n|---|---|---|---|---|---|---|\n";
    for (const auto& p : json_array(result, "policies"))
        out += "| " + cell(json_string(p, "label")) + " | " + range(json_object(p, "support")) + " | " + range(json_object(p, "against")) +
               " | " + range(json_object(p, "strongAgainst")) + " | " + points(json_number(p, "strictNet")) + "〜" +
               points(json_number(p, "optimisticNet")) + " | " + json_string(p, "patternLabel") + " | " + chasm_text(p) + " |\n";

    out += "\n厳しめ〜甘めは、裏で失うものと変化への抵抗を 1.5 倍 / 0.5 倍にしたときの 賛成 - 反対。今のままで満足と答えた人は " +
           range(json_object(result, "satisfied")) + "。\n";
    out += "\n層ごとの 賛成 - 反対 (前提を揺らしても向きが変わらない層だけ):\n\n";
    for (const auto& p : json_array(result, "policies")) out += "- **" + json_string(p, "label") + ":** " + clear_segments(p) + "\n";

    out += "\n## 集団比\n\n「周りの何割が使っていれば使うか」で分けた。教科書の比率 (2.5 / 13.5 / 34 / 34 / 16%) は当てはめていない。隔たりは使う人の中の比率と教科書の違い (0% = 同じ)。\n\n| 施策 |";
    std::string rule = "|---|";
    const auto& policies = json_array(result, "policies");
    if (!policies.empty())
        for (const auto& g : json_array(policies[0], "groups")) {
            out += " " + json_string(g, "label") + " |";
            rule += "---|";
        }
    out += " 隔たり |";
    rule += "---|";
    out += "\n" + rule + "\n";
    for (const auto& p : policies) {
        out += "| " + cell(json_string(p, "label")) + " |";
        for (const auto& g : json_array(p, "groups")) out += " " + pct(json_number(json_object(g, "share"), "mid")) + " |";
        const auto gap = json_opt_number(json_object(p, "diffusion"), "textbookGap");
        out += " " + (gap ? pct(*gap) : std::string("使う人なし")) + " |";
        out += "\n";
    }

    out += "\n## 方向の強さ\n\n| 軸 | 寄せる側 | 強さ | 1 目盛りの効果 | 実際の感想 |\n|---|---|---|---|---|\n";
    for (const auto& d : json_array(result, "directions")) {
        const auto& check = json_object(d, "check");
        // 割合は「寄せる側」を望む人で見せる。
        const bool high = json_string(d, "towardSide") == "high";
        const auto share = [&](double value) { return pct(high ? value : 1 - value); };
        const auto observed = json_opt_number(check, "observedHigh");
        out += "| " + cell(json_string(d, "label")) + " | " + cell(json_string(d, "toward")) + " | " + json_string(d, "verdictLabel") + " | " +
               range(json_object(d, "effect"), true) + " | " + json_string(check, "label") + " (" +
               (observed ? "望む人は感想で " + share(*observed) + "、擬似回答で " + share(json_number(check, "simulatedHigh")) + "、" : "") +
               js_number_to_string(json_number(check, "voicesLow") + json_number(check, "voicesHigh")) + " 件) |\n";
    }

    out += "\n1 目盛りの効果は、寄せる側へ軸の幅の半分だけ動かしたときの賛成率の変化。層ごとに見ると:\n\n";
    for (const auto& d : json_array(result, "directions"))
        out += "- **" + json_string(d, "label") + "を「" + json_string(d, "toward") + "」へ:** " + clear_segments(d) + "\n";

    const auto& writing = json_object(result, "writing");
    if (!json_array(writing, "proposals").empty()) {
        out += "\n## 提案\n";
        for (const auto& p : json_array(writing, "proposals")) out += "\n### " + json_string(p, "title") + "\n\n" + json_string(p, "body") + "\n";
    }
    if (!json_array(writing, "opinions").empty()) {
        out += "\n## 代表の意見 (擬似人格の言葉)\n\n";
        for (const auto& o : json_array(writing, "opinions"))
            out += "- **" + json_string(o, "segment") + "、「" + json_string(o, "policy") + "」に" + (json_number(o, "side") > 0 ? "賛成" : "反対") +
                   ":** " + json_string(o, "text") + "\n";
    }

    out += "\n## この結果を決めているもの\n\n材料を 1 つ抜いて計算し直したときの、賛成 - 反対 の最大の動きと、答えの側が変わった人の割合。\n\n";
    for (const auto& a : json_array(result, "ablations")) {
        double largest = 0;
        for (const auto& v : json_array(a, "netChange"))
            if (std::abs(v.get<double>()) > std::abs(largest)) largest = v.get<double>();
        out += "- **" + json_string(a, "label") + ":** " + points(largest) + "、答えが変わった人 " + pct(json_number(a, "answersChanged")) + "\n";
    }

    out += "\n## 限界\n\n- 答えたのは擬似人格で、実在の遊び手ではない。割合は「この前提ならこうなる」という読み方をする。\n"
           "- 回帰は、経験則表・感想・人格に入れたものしか返せない。上の「決めているもの」で LLM の経験則の割合が大きいほど、LLM の思い込みに近い。\n";
    if (checked) out += "- 照合に使った感想は、感想を書く人の声で、遊び手全体の比率ではない。\n";
    if (const auto& cross = json_object(result, "crossCheck"); !cross.empty())
        out += "- 擬似人格に直接答えさせた " + js_number_to_string(json_number(cross, "respondents")) + " 人との見比べでは、賛否の側の一致は " +
               pct(json_number(cross, "sameSide")) + "。どちらも LLM が元なので、正しさの証明にはならない。\n";
    if (const auto& who = json_object(result, "personas"); !who.empty()) {
        const auto from = [&](const char* source, const char* version) {
            return (json_string(who, source) == "histrio" ? "Histrio から読んだ" : "同梱の写し") + (" (" + json_string(who, version) + ")");
        };
        out += "- 擬似人格は " + js_number_to_string(json_number(who, "count")) + " 体。人生脚本の型は" + from("source", "version") + "、経験エンジンの型は" +
               from("experienceSource", "experienceVersion") + "。\n";
    }
    for (const auto& note : json_array(result, "notes"))
        if (note.is_string()) out += "- " + note.get<std::string>() + "\n";
    return out;
}

} // namespace di::opinion_survey
