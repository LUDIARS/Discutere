// 結果の JSON を人が読む文書にする (画面の「書き出し」と CLI が使う)。
#include <cmath>
#include <map>

#include "base/strings.hpp"
#include "opinion_survey/respondent_axes.hpp"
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
/** 全体より賛成 (up) か反対に寄る層の名前。値は出さない。寄りの計算が無い前の版の結果は、やり直しを促す。 */
std::string leaning_segments(const Json& policy, bool up) {
    if (!policy.contains("leanBySegment")) return "やり直すと出る";
    std::string out;
    for (const auto& s : json_array(policy, "leanBySegment"))
        if (json_bool(s, "clear") && (json_number(json_object(s, "value"), "mid") > 0) == up)
            out += (out.empty() ? "" : "、") + json_string(s, "label");
    return out.empty() ? "はっきりした層なし" : out;
}
/** 計算の順位。1 ポイントに丸めて並んだ施策は同じ範囲で出す。 */
std::string rank_text(const Json& policy) {
    if (!policy.contains("rank")) return "やり直すと出る";
    const auto from = json_int(policy, "rank"), to = json_int(policy, "rankTo");
    return std::to_string(from) + (to > from ? "〜" + std::to_string(to) : "") + " 位";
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

    const auto& policies = json_array(result, "policies");
    out += "\n## 施策どうしの違い (計算で作った回答から)\n\n経験則・副作用・人格から計算した回答。賛成や反対の多さは実際の数字と照合していないので読まず、違いだけを読む。\n\n"
           "| 施策 | 並び | 全体より賛成に寄る層 | 全体より反対に寄る層 | 裏で失うもの | 厳しさで動く幅 |\n|---|---|---|---|---|---|\n";
    for (const auto& p : policies) {
        std::string losses;
        for (const auto& loss : json_array(p, "sideEffects"))
            if (loss.is_string()) losses += (losses.empty() ? "" : "、") + loss.get<std::string>();
        if (losses.empty()) losses = p.contains("sideEffects") ? "なし" : "やり直すと出る";
        const double swing = std::round(std::abs(json_number(p, "optimisticNet") - json_number(p, "strictNet")) * 100);
        out += "| " + cell(json_string(p, "label")) + " | " + rank_text(p) + " | " + cell(leaning_segments(p, true)) + " | " +
               cell(leaning_segments(p, false)) + " | " + cell(losses) + " | " + js_number_to_string(swing) + " ポイント |\n";
    }
    out += "\n";
    if (!json_object(result, "direct").empty()) out += "下の「施策への賛否」と順番が食い違うことがある。向きは下の表を、施策どうしの差がどこから来るかはこの表を読む。";
    out += "層は、前提を揺らしても寄る向きが変わらないものだけ。厳しさで動く幅は、裏で失うものと変化への抵抗を 0.5 倍から 1.5 倍にしたときの 賛成 - 反対 の動き。\n";

    // 行動の層 (実験用。既定では切ってある) を入れた計算のときだけ、欄がある。
    if (!policies.empty() && policies[0].contains("behavioralGap")) {
        out += "\n## 行動の層によるズレ (実験)\n\n"
               "損失回避・サンクコスト・不公平感・現在バイアス・初期値の効果・確率の感じ方を式で足したときに、賛成 - 反対 がどれだけ動くか。"
               "係数と施策ごとの入力は実際の数字と照合していない。ズレの大きさではなく、施策どうしでどれが動きやすいかを読む。\n\n"
               "| 施策 | ズレ (入れた計算 − 入れない計算) | すぐの反応と長い目の差 | 効いた項 |\n|---|---|---|---|\n";
        for (const auto& p : policies) {
            const double lt_mid = json_number(json_object(p, "longTermNet"), "mid");
            const double beh_mid = json_number(json_object(p, "support"), "mid") - json_number(json_object(p, "against"), "mid");
            const auto& bd = json_object(p, "biasBreakdown");
            struct Factor {
                const char* key;
                const char* label;
            };
            // lossAversion の欄は価値のべき乗も含むので、損だけでなく得の感じ方も動く。
            constexpr Factor kFactors[] = {
                {"lossAversion", "得と損の感じ方"}, {"sunkCost", "サンクコスト"},   {"inequity", "不公平感"},
                {"presentBias", "現在バイアス"},    {"defaultEffect", "初期値の効果"}, {"probabilitySalience", "確率の感じ方"},
            };
            std::string drivers;
            for (const auto& f : kFactors) {
                const double v = json_number(bd, f.key);
                if (std::abs(v) < 0.03) continue;
                drivers += (drivers.empty() ? "" : "、") + std::string(f.label) + " (" + (v > 0 ? "押し上げる" : "押し下げる") + ")";
            }
            if (drivers.empty()) drivers = "目立つ項なし";
            out += "| " + cell(json_string(p, "label")) + " | " + range(json_object(p, "behavioralGap"), true) + " | " +
                   points(lt_mid - beh_mid) + " | " + cell(drivers) + " |\n";
        }
    }

    out += "\n## 施策への賛否\n\n";
    if (const auto& direct = json_object(result, "direct"); !direct.empty()) {
        out += "LLM に「遊び手全体に聞いたらどう割れるか」を直接見積もらせた向きと幅。実在の遊び手に聞いたものではない。\n\n"
               "| 施策 | 向き | 幅 |\n|---|---|---|\n";
        std::map<std::string, std::string> labels;
        for (const auto& p : policies) labels[json_string(p, "id")] = json_string(p, "label");
        for (const auto& p : json_array(direct, "policies"))
            out += "| " + cell(labels[json_string(p, "id")]) + " | " + json_string(p, "leanLabel") + " | " + json_string(p, "rangeLabel") + " |\n";
        out += "\n幅は、同じ聞き方を結果の分かっている日本語の投票・調査で採点したとき (direct-split-2026-12-24.md) に、見積もりと実際の差の 9 割が収まった大きさ。"
               "この調査で確かめたものではなく、モデルが違えば同じとは限らない。割合の数字は、1 件ずつでは大きく外れるので出さない。\n";
    } else if (result.contains("direct")) {
        out += "**賛否の向きは出せていない。** 直接の見積もりが取れなかった (理由は「限界」)。計算の賛成率では代えない。\n";
    } else {
        out += "この調査は向きの見積もりより前のもの。分析をやり直すと出る。提案の文章には、前の版の賛成率が入っていることがある。\n";
    }

    if (const auto& reactions = json_object(result, "reactions"); !reactions.empty()) {
        out += "\n## 出そうな反応 (LLM が自由に書いたもの)\n\n"
               "施策の名前と変わるところだけを見せ、告知のあとに遊び手の間で出そうな反応を、型を与えずに書かせた。"
               "実在の声ではなく、実際の反応と照合していない。人数は LLM の見立てなので、数字にせず言葉で示す。\n";
        std::map<std::string, std::string> labels;
        for (const auto& p : policies) labels[json_string(p, "id")] = json_string(p, "label");
        for (const auto& p : json_array(reactions, "policies")) {
            out += "\n### " + cell(labels[json_string(p, "id")]) + "\n\n人数で見た向きは「" + json_string(p, "leanLabel") + "」";
            if (const auto loud = json_opt_string(p, "loudLeanLabel")) out += "、自分から言う人だけで見ると「" + *loud + "」";
            if (const auto full = json_opt_string(p, "fullLeanLabel")) out += "、全部読んだ人だけで見ると「" + *full + "」";
            out += "。自分からは言わない人は" + json_string(p, "silentLabel") + "。";
            if (const auto unread = json_opt_string(p, "unreadLabel")) out += "中身を読んでいない人は" + *unread + "。";
            if (json_number(p, "againstButUse") >= 0.05) out += "反対と言いながら使う人がいる。";
            if (json_number(p, "supportButIdle") >= 0.05) out += "賛成と言うが使わない人がいる。";
            if (json_bool(p, "conflictsWithDirect"))
                out += "**上の「施策への賛否」と向きが逆。** 同じ LLM でも聞き方で向きが変わっているので、この施策の向きは当てにしない。";
            out += "\n\n| 一言 | どんな人 | 何に反応 | 賛否 | 人数 | 声 | 実際は | 読んだ範囲 |\n|---|---|---|---|---|---|---|---|\n";
            for (const auto& r : json_array(p, "items"))
                out += "| " + cell(json_string(r, "text")) + " | " + cell(json_string(r, "who")) + " | " + cell(json_string(r, "about")) + " | " +
                       json_string(r, "stanceLabel") + " | " + json_string(r, "shareLabel") + " | " + json_string(r, "loudLabel") + " | " +
                       json_string(r, "actLabel") + " | " + json_opt_string(r, "readLabel").value_or("—") + " |\n";
        }
    }

    out += "\n## 集団比\n\nこの節は計算で作った回答から出している。計算は反対に寄る癖があり、副作用の数え方を直したあとも実際の数字と照合していない。使う人は少なめに出ているおそれがあるので、施策どうしの違いとして読む。\n\n「周りの何割が使っていれば使うか」で分けた。教科書の比率 (2.5 / 13.5 / 34 / 34 / 16%) は当てはめていない。隔たりは使う人の中の比率と教科書の違い (0% = 同じ)。\n\n| 施策 |";
    std::string rule = "|---|";
    if (!policies.empty())
        for (const auto& g : json_array(policies[0], "groups")) {
            out += " " + json_string(g, "label") + " |";
            rule += "---|";
        }
    out += " 隔たり | キャズム |";
    rule += "---|---|";
    out += "\n" + rule + "\n";
    for (const auto& p : policies) {
        out += "| " + cell(json_string(p, "label")) + " |";
        for (const auto& g : json_array(p, "groups")) out += " " + pct(json_number(json_object(g, "share"), "mid")) + " |";
        const auto gap = json_opt_number(json_object(p, "diffusion"), "textbookGap");
        out += " " + (gap ? pct(*gap) : std::string("使う人なし")) + " | " + chasm_text(p) + " |";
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

    if (const auto& md = json_object(result, "multidim"); !md.empty()) {
        out += "\n## 多次元構造分析 (PLS・交互作用・派閥クラスタ)\n\n";
        std::map<std::string, std::string> axis_labels;
        for (const auto& d : json_array(result, "directions")) axis_labels[json_string(d, "id")] = json_string(d, "label");
        std::map<std::string, std::string> person_labels;
        for (const auto& a : RESPONDENT_AXES) person_labels[std::string(a.id)] = std::string(a.label);
        const auto human_col = [&](const std::string& raw) -> std::string {
            if (raw.starts_with("axis:")) {
                const auto id = raw.substr(5);
                return axis_labels.contains(id) ? "施策軸「" + axis_labels[id] + "」" : id;
            }
            if (raw.starts_with("person:")) {
                const auto id = raw.substr(7);
                return person_labels.contains(id) ? "特性「" + person_labels[id] + "」" : id;
            }
            return raw;
        };

        const auto& pls = json_object(md, "pls");
        const auto& cols = json_array(pls, "columns");
        const auto& vips = json_array(pls, "vip");
        std::string top_vips;
        for (std::size_t i = 0; i < cols.size() && i < vips.size(); ++i) {
            if (!cols[i].is_string() || !vips[i].is_number()) continue;
            const double v = vips[i].get<double>();
            if (v < 1.0) continue;
            top_vips += (top_vips.empty() ? "" : "、") + human_col(cols[i].get<std::string>()) + " (VIP " +
                        js_number_to_string(std::round(v * 100) / 100.0) + ")";
        }
        if (!top_vips.empty()) out += "- **主要因 (PLS VIP ≥ 1.0):** " + top_vips + "\n";

        std::string top_inter;
        int inter_shown = 0;
        for (const auto& inter : json_array(md, "interactions")) {
            if (!json_bool(inter, "significant") || inter_shown >= 5) continue;
            const double eff = json_number(inter, "effect");
            const auto rid = json_string(inter, "respondentAxis");
            const auto pid = json_string(inter, "policyAxis");
            const auto rlabel = person_labels.contains(rid) ? person_labels[rid] : rid;
            const auto plabel = axis_labels.contains(pid) ? axis_labels[pid] : pid;
            top_inter += (top_inter.empty() ? "" : "、") + rlabel + " × " + plabel + " (" + (eff > 0 ? "+" : "") +
                         js_number_to_string(std::round(eff * 100) / 100.0) + ")";
            ++inter_shown;
        }
        out += "- **強い交互作用 (回答者軸 × 施策軸、多重比較補正済み):** " +
               (top_inter.empty() ? std::string("有意な交互作用なし") : top_inter) + "\n";

        const auto& clusters = json_array(md, "clusters");
        const auto& svd = json_array(md, "svdVariance");
        const double svd_sum = (svd.size() >= 2 && svd[0].is_number() && svd[1].is_number())
                                   ? (svd[0].get<double>() + svd[1].get<double>())
                                   : 0.0;
        const auto split_opt = json_opt_number(md, "factionSplitShare");
        const auto same_k_opt = json_opt_number(md, "clusterKShare");
        bool has_split_axis = false;
        for (const auto& d : json_array(result, "directions"))
            if (json_string(d, "verdict") == "split") has_split_axis = true;

        if (clusters.size() <= 1) {
            out += "- **意見クラスタ:** クラスタ分析では派閥を分けられなかった（主成分上位 2 軸の累積寄与率 " + pct(svd_sum);
            if (split_opt) out += "、やり直しで派閥ありと出た割合 " + pct(*split_opt);
            out += "）\n";
            if (has_split_axis)
                out += "  - なお、事前セグメント別では「層で割れる」軸があるため、上の「方向の強さ」の層別結果も参照すること。\n";
        } else {
            const double sil = json_number(md, "silhouette");
            const bool unstable = (split_opt && *split_opt < 0.5) || (same_k_opt && *same_k_opt < 0.5);
            out += "- **発見された意見クラスタ:** " + std::to_string(clusters.size()) + " 派閥";
            if (unstable) out += "（不安定 — 前提を揺らすと派閥数や割れ方が変わる）";
            out += " (シルエット係数 " + js_number_to_string(std::round(sil * 100) / 100.0) +
                   "、主成分上位 2 軸の累積寄与率 " + pct(svd_sum);
            if (split_opt && same_k_opt)
                out += "、やり直しで派閥あり " + pct(*split_opt) + " / 同じ派閥数 " + pct(*same_k_opt);
            out += ")\n";
            for (const auto& c : clusters) {
                out += "  - クラスタ " + std::to_string(json_int(c, "id") + 1) + ": " + pct(json_number(c, "share")) +
                       " (擬似回答者 " + std::to_string(json_int(c, "count")) + " 人、主構成層: " +
                       json_string(c, "dominantSegmentLabel") + ")\n";
            }
        }
    }

    if (const auto& markets = json_array(result, "byMarket"); !markets.empty()) {
        out += "\n## 市場どうしの違い (計算で作った回答から)\n\n全市場を合わせた 賛成 - 反対 と比べて、どちらへ寄るか。\n\n| 市場 | シェア | 標本数 |";
        std::string mrule = "|---|---|---|";
        for (const auto& p : policies) {
            out += " " + cell(json_string(p, "label")) + " |";
            mrule += "---|";
        }
        out += "\n" + mrule + "\n";
        for (const auto& m : markets) {
            out += "| " + cell(json_string(m, "label")) + " | " + pct(json_number(m, "marketShare")) + " | " +
                   std::to_string(json_int(m, "respondents")) + " |";
            for (const auto& mp : json_array(m, "policies")) {
                const auto& lean = json_object(mp, "lean");
                out += std::string(" ") + (lean.empty()                  ? "やり直すと出る"
                                           : !json_bool(lean, "clear") ? "違いははっきりしない"
                                           : json_number(json_object(lean, "value"), "mid") > 0 ? "全体より賛成に寄る"
                                                                                                : "全体より反対に寄る") + " |";
            }
            out += "\n";
        }
    }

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

    if (const auto& view = json_object(result, "limitedView"); !view.empty()) {
        const auto& assumed = json_object(view, "assumed");
        const auto& shares = json_object(view, "shares");
        std::map<std::string, std::string> labels;
        for (const auto& p : policies) labels[json_string(p, "id")] = json_string(p, "label");
        out += "\n## 全員が全部読むわけではないとしたら (試算)\n\n"
               "上の計算は、全員が施策の中身を全部読んで答えたものとしている。ここでは同じ人たちについて、読んでいない人 (" +
               pct(json_number(assumed, "none")) + ") は気分だけで、全部読んだ人 (" + pct(json_number(assumed, "full")) +
               ") は頭に置ける " + js_number_to_string(json_number(assumed, "capacityMin", 3)) + "〜" +
               js_number_to_string(json_number(assumed, "capacityMax", 5)) +
               " 点までで、残りは目についた 1 点だけで答えたとして計算し直した。熱量の高い人ほど読むと置いている。"
               "括弧は、読む人をもっと少なく・多く置いた場合まで含めた範囲。\n\n"
               "借りた値: 中身を読む人の割合は、ニュースの共有の約 75% が記事を開かずに行われたという調査 (Sundar ら 2025) と、"
               "共有されたリンクの 59% が開かれなかったという調査 (Gabielkov ら 2016) から、" + pct(json_number(assumed, "full")) + " と " +
               pct(json_number(assumed, "mostReaders", 0.41)) + " (多く置いた場合)。頭に置ける点の数は作業記憶の容量 (Cowan 2001)。"
               "どれもゲームの告知で測った値ではなく、この調査の遊び手と照合していない。読んでいない人の割合は作業値。\n\n"
               "できた回答者では、読んでいない " + pct(json_number(shares, "none")) + " / 1 点だけ " + pct(json_number(shares, "glance")) +
               " / 全部 " + pct(json_number(shares, "full")) + "。答えの側が変わった人は " + pct(json_number(view, "answersChanged")) + "。" +
               (json_bool(view, "rankChanged") ? "**施策の並びが入れ替わる。** 並びは、どこまで読まれるかに左右される。"
                                               : "施策の並びは、読む人の割合を変えても入れ替わらない。") +
               "\n\n| 施策 | 賛成 - 反対 の動き | 「どちらでもない」の動き | 並び | 1 点だけ読む人がいちばん見る点 |\n|---|---|---|---|---|\n";
        for (const auto& p : json_array(view, "policies")) {
            const auto& focus = json_object(p, "focus");
            const int rank = static_cast<int>(json_number(p, "rank")), limited = static_cast<int>(json_number(p, "rankLimited"));
            out += "| " + cell(labels[json_string(p, "id")]) + " | " + range(json_object(p, "netChange"), true) + " | " +
                   points(json_number(p, "neutralChange")) + " | " +
                   (rank == limited ? std::to_string(rank) + " 位のまま" : std::to_string(rank) + " 位 → " + std::to_string(limited) + " 位") + " | " +
                   (focus.empty() ? std::string("—")
                                  : cell(json_string(focus, "label")) + (json_string(focus, "kind") == "side_effect" ? " (副作用)" : "") + "、" +
                                        pct(json_number(focus, "share"))) +
                   " |\n";
        }
    }

    out += "\n## 限界\n\n- 答えたのは擬似人格で、実在の遊び手ではない。賛否の向きは LLM の見積もり、違いや動きは「この前提ならこうなる」という読み方をする。\n"
           "- 回帰は、経験則表・感想・人格に入れたものしか返せない。上の「決めているもの」で LLM の経験則の割合が大きいほど、LLM の思い込みに近い。\n";
    if (checked) out += "- 照合に使った感想は、感想を書く人の声で、遊び手全体の比率ではない。\n";
    if (const auto& fit = json_object(result, "fit"); !fit.empty()) {
        const auto conv = json_int(fit, "convergedReplications", 0);
        const auto tot = json_int(fit, "totalReplications", 0);
        if (tot > 0 && conv < tot) {
            out += "- やり直しのうち回帰が収束したのは " + std::to_string(conv) + " / " + std::to_string(tot) +
                   " 回（未収束の回は 0 で埋めず除外）。\n";
        }
    }
    if (const auto& llm_info = json_object(result, "llm"); !llm_info.empty()) {
        const auto model = json_string(llm_info, "model");
        out += model.empty() ? std::string("- 見積もりと文章のモデルは指定していない (LLM クライアントの既定)。モデルが変わると賛否の向きも変わりうる。\n")
                             : "- 見積もりと文章に使ったモデル: `" + model + "`。モデルが変わると賛否の向きも変わりうる。\n";
    }
    if (const auto& direct = json_object(result, "direct"); !direct.empty()) {
        if (const auto rho = json_opt_number(direct, "rankCorrelation"); rho && *rho < 0.3) {
            out += "- **警告:** 直接の答えと計算の並びが合わない (Spearman ρ = " + js_number_to_string(std::round(*rho * 100) / 100.0) +
                   ")。経験則表・副作用の前提と、直接の見積もりの両方を見直すこと。\n";
        }
        out += "- 賛否の向きがどれだけ当たるかは、この調査では確かめていない。前の採点は direct-split-2026-12-24.md にある。\n";
    }
    if (const auto& reactions = json_object(result, "reactions"); !reactions.empty())
        out += "- 「出そうな反応」は LLM が自由に書いたもので、計算で作った回答とも、実際の反応とも照合していない。"
               "向きを決める材料ではなく、見落としている反応に気づくために読む。\n";
    if (result.contains("model") && json_bool(json_object(result, "model"), "behavioralModel"))
        out += "- 行動の層 (損失回避など) を入れて計算した。係数と施策ごとの入力は実際の数字と照合していない実験用の設定。\n";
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
