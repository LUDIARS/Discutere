// 二段階の評価の計算部: 選抜と元の構成への戻し方、同じ人を使うこと、足りない材料を点にしないこと。
#include <algorithm>
#include <cmath>
#include <map>

#include "base/env.hpp"
#include "base/fsutil.hpp"
#include "base/json.hpp"
#include "check.hpp"
#include "opinion_survey/engagement.hpp"
#include "opinion_survey/personas.hpp"

using namespace di;
using namespace di::opinion_survey;

namespace {

Json read_json(const std::string& path) { return parse_json_or_throw(fs::read_file(path, 1u << 20).value(), {1u << 20, 200'000, 16}); }

std::vector<PersonaTrait> bundled_personas() {
    static const auto personas = load_personas(integrations::HistrioClient(""), env::get("DI_REPO_ROOT").value_or("..")).traits;
    return personas;
}

std::vector<PersonaTrait> experiences() {
    auto all = bundled_personas();
    std::erase_if(all, [](const PersonaTrait& p) { return p.concerns.empty(); });
    return all;
}

Claim helps(std::string concern, double strength) { return {std::move(concern), 1, strength, Severity::ordinary}; }
Claim harms(std::string concern, double strength, Severity severity = Severity::ordinary) {
    return {std::move(concern), -1, strength, severity};
}

FirstLookCard card(std::vector<Claim> claims, std::array<std::optional<double>, LOOK_AXES.size()> look = {0.8, 0.5, std::nullopt, -0.6}) {
    FirstLookCard out;
    out.observations = {{"見えること", "visual", "見えること", false}};
    for (auto& claim : claims) out.claims.push_back({std::move(claim), 0});
    out.look = look;
    out.novelty = 0.3;
    return out;
}

GameEvent event(Phase phase, std::vector<Claim> claims, bool repeats = false) { return {phase, "場面", "場面", repeats, std::move(claims)}; }

SpecReading good_spec() {
    return {{event(Phase::onboarding, {helps("access", 0.6)}), event(Phase::core, {helps("mastery", 0.8), helps("delight", 0.7)}, true),
             event(Phase::reward, {helps("standing", 0.6), helps("continuity", 0.5)}), event(Phase::revisit, {helps("novelty", 0.6)})}};
}
SpecReading bad_spec() {
    return {{event(Phase::onboarding, {harms("speed", 0.7)}), event(Phase::core, {harms("quality", 0.7), harms("delight", 0.6)}, true),
             event(Phase::economy, {harms("cost", 0.9), harms("fairness", 0.7)}), event(Phase::revisit, {harms("autonomy", 0.8)})}};
}

/** 見た目は良いが遊ぶとつらい A と、見た目は弱いが遊ぶと良い B。 */
std::vector<Candidate> crossed() {
    return {{"a", "A", "1", card({helps("delight", 0.8), helps("quality", 0.7), helps("novelty", 0.6)}), bad_spec()},
            {"b", "B", "1", card({harms("quality", 0.5), helps("delight", 0.3)}, {-0.4, std::nullopt, 0.2, 0.5}), good_spec()}};
}

/** 初見では大半の人が決めかねる 2 候補。選ばれない層が大きいので、抜き取りと重みが効く。 */
std::vector<Candidate> quiet() {
    SpecReading split{{event(Phase::onboarding, {helps("delight", 0.7), harms("speed", 0.5)}), event(Phase::core, {helps("mastery", 0.9), harms("access", 0.6)}, true),
                       event(Phase::challenge, {helps("standing", 0.8), harms("autonomy", 0.7)}), event(Phase::revisit, {helps("continuity", 0.8), harms("cost", 0.4)})}};
    SpecReading other{{event(Phase::onboarding, {helps("autonomy", 0.6)}), event(Phase::core, {helps("people", 0.8), harms("mastery", 0.6)}),
                       event(Phase::social, {helps("people", 0.8), harms("safety", 0.6)}), event(Phase::reward, {helps("cost", 0.7), harms("standing", 0.5)})}};
    return {{"a", "A", "1", card({helps("delight", 0.5), harms("quality", 0.5), helps("mastery", 0.4)}, {0.9, -0.5, 0.2, 0.7}), split},
            {"b", "B", "1", card({helps("people", 0.5), harms("speed", 0.6), helps("autonomy", 0.3)}, {-0.8, 0.6, -0.4, std::nullopt}), other}};
}

EngagementOptions options() {
    EngagementOptions o;
    o.seed = 7;
    return o;
}

/** 点を手で決めたパネル。先頭 40% が A を、残りが B を好む。 */
struct Control {
    Panel panel;
    std::vector<std::optional<double>> a, b;
};
Control control(std::size_t people) {
    Control out;
    out.panel = build_panel(bundled_personas(), 1);
    out.panel.people.resize(people);
    for (std::size_t i = 0; i < people; ++i) {
        const bool first = i < people * 2 / 5;
        out.panel.people[i].experience = i;
        out.a.push_back(first ? 90 : 20);
        out.b.push_back(first ? 60 : 80);
    }
    return out;
}

} // namespace

TEST_CASE("the bundled copy gives the same opinions as Histrio") {
    const auto fixture = read_json(di::test::fixtures_dir() + "/opinion_survey/histrio-evaluate.json");
    std::vector<std::vector<Claim>> items;
    for (const auto& item : json_array(fixture, "items")) {
        auto& claims = items.emplace_back();
        for (const auto& c : json_array(item, "claims"))
            claims.push_back({json_string(c, "concern"), json_string(c, "direction") == "helps" ? 1 : -1, json_number(c, "strength"),
                              severity_from(json_string(c, "severity", "ordinary")).value()});
    }
    const auto personas = experiences();
    CHECK_EQ(json_array(fixture, "rows").size(), personas.size());
    std::size_t refused = 0;
    for (std::size_t p = 0; p < personas.size(); ++p) {
        const auto& row = json_array(fixture, "rows")[p];
        CHECK_EQ(json_string(row, "persona"), personas[p].id);
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& expected = row["results"][i];
            const auto actual = form_opinion(personas[p], items[i]);
            // 写しの関心の強さは 4 桁に丸めてあるので、その分だけずれる。
            for (const auto& [key, value] : std::map<std::string, double>{
                     {"position", actual.position}, {"refusal", actual.refusal}, {"conflict", actual.conflict}, {"stake", actual.stake}})
                CHECK(std::abs(value - json_number(expected, key)) < 5e-4);
            refused += actual.refusal >= 0.5 ? 1 : 0;
            CHECK(actual.refusal < 0.5 || actual.position <= 0);
        }
    }
    CHECK(refused > 20);  // 取り返しのつかない損の式も通っている。
    CHECK(form_opinion(personas[0], {}).undetermined);
}

TEST_CASE("claims are merged without dropping losses that cannot be offset") {
    std::vector<Claim> claims{helps("delight", 0.5), helps("delight", 0.5), harms("access", 0.1, Severity::exclusion)};
    const auto merged = merge_claims(claims);
    CHECK_EQ(merged.size(), 2u);
    CHECK(std::abs(merged[0].strength - 0.75) < 1e-12);
    for (const auto* id : {"speed", "quality", "safety", "cost", "novelty", "continuity", "people", "mastery", "autonomy", "fairness", "standing"}) {
        claims.push_back(helps(id, 0.6));
        claims.push_back(harms(id, 0.6));
    }
    const auto capped = merge_claims(claims);
    CHECK_EQ(capped.size(), EVALUATE_MAX_CLAIMS);
    CHECK(std::ranges::any_of(capped, [](const Claim& c) { return c.severity == Severity::exclusion; }));
}

TEST_CASE("the majority is counted on the same people, not on each candidate's own fans") {
    // 計画書の最小対照: A だけに惹かれた 40% は 90/60、B だけに惹かれた 60% は 20/80。
    const auto c = control(500);
    const auto everyone = compare_pair(weighted_scores(c.panel, select_everyone(500), c.a, c.b), 3, 1);
    CHECK(everyone.has_value());
    CHECK(std::abs(everyone->preferB - 0.6) < 1e-12);
    CHECK(std::abs(everyone->preferA - 0.4) < 1e-12);
    CHECK(std::abs(everyone->meanA - 48) < 1e-9);
    CHECK(std::abs(everyone->meanB - 72) < 1e-9);
    CHECK(everyone->lean == Lean::support);  // 選抜内の平均 (A 90 > B 80) につられない。

    // B の人が選抜に入らず 1 割だけ抜かれても、抽出率で戻せば同じ多数派になる。
    Selection part;
    part.coversPanel = true;
    for (std::size_t i = 0; i < 500; ++i) {
        if (i < 200) part.picks.push_back({Route::strong, 1, 0});
        else part.picks.push_back(i % 10 == 0 ? Pick{Route::audit, 0.1, 1} : Pick{Route::skipped, 0, 1});
    }
    const auto sampled = compare_pair(weighted_scores(c.panel, part, c.a, c.b), 3, 1);
    CHECK_EQ(sampled->people, 230u);
    CHECK(std::abs(sampled->preferB - 0.6) < 1e-12);
    CHECK(std::abs(sampled->meanA - 48) < 1e-9);

    // 抜き取りで覆えていなければ、抜いた人を混ぜずに「興味を持った人」だけを数える。
    part.coversPanel = false;
    const auto keen_only = compare_pair(weighted_scores(c.panel, part, c.a, c.b), 3, 1);
    CHECK_EQ(keen_only->people, 200u);
    CHECK(keen_only->preferB == 0);
}

TEST_CASE("selection is fixed in advance, unions candidates and records the sampling rate") {
    const auto panel = build_panel(bundled_personas(), 7);
    CHECK_EQ(panel.people.size(), 48u * 12u);
    const auto candidates = crossed();
    const auto evaluate = local_evaluator(panel.experiences);
    const auto result = analyze_engagement(panel, candidates, evaluate, options(), EngagementMode::two_stage);
    const auto& selection = result.selection;
    CHECK(selection.strong > 0);
    for (const auto& stratum : selection.strata) CHECK_EQ(stratum.sampled, std::min(stratum.people, std::max<std::size_t>(12, (stratum.people + 9) / 10)));
    CHECK(selection.uncertain <= 57u);
    CHECK(selection.coversPanel);
    double back = 0;
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        const auto& pick = selection.picks[i];
        const double best = std::max(result.firsts[0][i].affinity, result.firsts[1][i].affinity);
        CHECK_EQ(pick.route == Route::strong, best >= 70);
        // 選ばれた人は両方の候補を評価し、選ばれなかった人には点が無い (0 点や平均で埋めない)。
        CHECK_EQ(result.deeps[0][i].has_value(), pick.route != Route::skipped);
        CHECK_EQ(result.deeps[1][i].has_value(), pick.route != Route::skipped);
        if (pick.probability > 0) back += 1 / pick.probability;
    }
    CHECK(std::abs(back - static_cast<double>(panel.people.size())) < 1e-6);  // 抽出率で元の人数へ戻る。
    CHECK_EQ(result.cost.deepPeople, selection.deep());

    const auto again = analyze_engagement(panel, candidates, evaluate, options(), EngagementMode::two_stage);
    for (std::size_t i = 0; i < panel.people.size(); ++i) CHECK(again.selection.picks[i].route == selection.picks[i].route);

    auto no_audit = options();
    no_audit.rule.auditRate = 0;
    no_audit.rule.auditMin = 0;
    const auto keen = analyze_engagement(panel, candidates, evaluate, no_audit, EngagementMode::two_stage);
    CHECK(!keen.selection.coversPanel);
    CHECK(!keen.candidates[0].deepOfAll.has_value());
    CHECK(!keen.candidates[0].hiddenKeen.has_value());
    CHECK(!keen.deepPairs.at(0).wholePanel);
}

TEST_CASE("by default everyone is analyzed deeply, and the two scores stay apart") {
    const auto panel = build_panel(bundled_personas(), 7);
    const auto evaluate = local_evaluator(panel.experiences);
    const auto result = analyze_engagement(panel, crossed(), evaluate, options());
    CHECK(result.mode == EngagementMode::all_deep);
    CHECK_EQ(result.cost.deepPeople, panel.people.size());
    CHECK_EQ(result.selection.strong + result.selection.uncertain + result.selection.audited, 0u);
    CHECK(result.selection.coversPanel);
    CHECK(result.deepPairs.at(0).wholePanel);
    for (std::size_t c = 0; c < 2; ++c) {
        std::size_t hidden = 0, strong = 0;
        for (std::size_t i = 0; i < panel.people.size(); ++i) {
            const bool liked = *result.deeps[c][i]->engagement >= 70;
            strong += liked ? 1 : 0;
            hidden += liked && result.firsts[c][i].affinity < 70 ? 1 : 0;
        }
        const auto n = static_cast<double>(panel.people.size());
        CHECK_EQ(result.candidates[c].deepOfAll->people, panel.people.size());
        CHECK(std::abs(result.candidates[c].deepOfAll->strongShare - static_cast<double>(strong) / n) < 1e-9);
        CHECK(std::abs(*result.candidates[c].hiddenKeen - static_cast<double>(hidden) / n) < 1e-9);  // 推定ではなく数えた値
    }
    CHECK(*result.candidates[1].hiddenKeen > 0);

    // 初見の点は、だれを深く分析するかで変わらない。
    const auto two = analyze_engagement(panel, crossed(), evaluate, options(), EngagementMode::two_stage);
    CHECK_EQ(two.candidates[0].first.mean, result.candidates[0].first.mean);
    CHECK_EQ(two.firstPairs.at(0).net.mid, result.firstPairs.at(0).net.mid);
    CHECK_EQ(two.candidates[0].deepOfKeen->mean, result.candidates[0].deepOfKeen->mean);
}

TEST_CASE("the audit sample restores the whole panel") {
    const auto panel = build_panel(bundled_personas(), 7);
    const auto candidates = quiet();
    const auto evaluate = local_evaluator(panel.experiences);
    double mean_off = 0, hidden_off = 0, raw_off = 0;
    std::vector<Route> previous;
    constexpr int kSeeds = 12;
    for (int seed = 1; seed <= kSeeds; ++seed) {
        auto o = options();
        o.seed = static_cast<std::uint64_t>(seed);
        o.params.strongAt = 58;  // この資料では 70 点を超える人がほとんどいないので、線を下げて数える。
        const auto two = analyze_engagement(panel, candidates, evaluate, o, EngagementMode::two_stage);
        const auto full = analyze_engagement(panel, candidates, evaluate, o, EngagementMode::all_deep);
        CHECK(two.selection.strata[0].people > 300);  // ほとんどの人は選ばれず、1 割だけ抜かれる。
        const auto &a = two.candidates[0], &truth = full.candidates[0];
        CHECK(*truth.hiddenKeen > 0.1);
        mean_off += (a.deepOfAll->mean - truth.deepOfAll->mean) / kSeeds;
        hidden_off += (*a.hiddenKeen - *truth.hiddenKeen) / kSeeds;

        double raw = 0, count = 0, keen = 0;
        std::vector<Route> routes;
        for (std::size_t i = 0; i < panel.people.size(); ++i) {
            routes.push_back(two.selection.picks[i].route);
            if (two.firsts[0][i].affinity >= 70) ++keen;
            if (!two.deeps[0][i]) continue;
            raw += *two.deeps[0][i]->engagement;
            ++count;
        }
        raw_off += (raw / count - truth.deepOfAll->mean) / kSeeds;
        CHECK_EQ(static_cast<double>(a.deepOfKeen->people), keen);  // 条件つきの点には、この候補を初見で強く好んだ人だけ。
        CHECK(routes != previous);  // seed が違えば、抜く人も違う。
        previous = std::move(routes);

        const auto& net = two.deepPairs.at(0).net;
        CHECK(net.lo < net.mid && net.mid < net.hi);
        CHECK(net.hi - net.lo > 0.03);
    }
    CHECK(std::abs(mean_off) < 0.6);
    CHECK(std::abs(hidden_off) < 0.04);
    CHECK(std::abs(raw_off) > 2 * std::abs(mean_off));  // 重みを掛けなければずれる資料で試している。
}

TEST_CASE("people just below the line are added, nearest first") {
    const auto panel = build_panel(bundled_personas(), 7);
    const auto result = analyze_engagement(panel, quiet(), local_evaluator(panel.experiences), options(), EngagementMode::two_stage);
    const auto gap = [&](std::size_t i) {
        double best = INFINITY;
        for (const auto& looks : result.firsts) best = std::min(best, (70 - looks[i].affinity) / looks[i].halfWidth);
        return best;
    };
    CHECK_EQ(result.selection.uncertain, 57u);  // 576 人の 1 割
    double farthest = 0, nearest_left = INFINITY;
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        const auto route = result.selection.picks[i].route;
        if (route == Route::uncertain) farthest = std::max(farthest, gap(i));
        if (route == Route::audit || route == Route::skipped) nearest_left = std::min(nearest_left, gap(i));
    }
    CHECK(farthest <= nearest_left);
    CHECK(farthest <= 1);
}

TEST_CASE("the first look never sees the spec, and the deep look keeps the same person") {
    const auto panel = build_panel(bundled_personas(), 7);
    auto reversed = bundled_personas();
    std::ranges::reverse(reversed);
    const auto other = build_panel(reversed, 7);
    for (const auto& person : panel.people) {
        const auto same = std::ranges::find(other.people, person.id, &PanelPerson::id);
        CHECK(same != other.people.end());
        CHECK(same->taste == person.taste && same->residual == person.residual);
    }

    auto candidates = crossed();
    std::vector<std::vector<Claim>> heard;
    const auto spy = [&, local = local_evaluator(panel.experiences)](const std::vector<std::size_t>& personas, const std::vector<std::vector<Claim>>& items) {
        if (heard.empty()) heard = items;
        return local(personas, items);
    };
    const auto before = analyze_engagement(panel, candidates, spy, options(), EngagementMode::two_stage);
    CHECK_EQ(heard.size(), 2u);  // 最初に聞くのは候補ごとのカードだけ。
    CHECK_EQ(heard[0].size(), candidates[0].card.claims.size());
    std::swap(candidates[0].reading, candidates[1].reading);
    const auto after = analyze_engagement(panel, candidates, local_evaluator(panel.experiences), options(), EngagementMode::two_stage);
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        CHECK(before.firsts[0][i].affinity == after.firsts[0][i].affinity);
        CHECK(before.selection.picks[i].route == after.selection.picks[i].route);
    }
    // 同じ問いの前と後: 後は、カードと仕様の論点を全部聞いた賛否。
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        const auto& deep = after.deeps[1][i];
        if (!deep) continue;
        std::vector<Claim> known;
        for (const auto& c : candidates[1].card.claims) known.push_back(c.claim);
        for (const auto& e : candidates[1].reading.events) known.insert(known.end(), e.claims.begin(), e.claims.end());
        CHECK(deep->likingBefore == after.firsts[1][i].liking);
        CHECK(std::abs(deep->likingAfter - form_opinion(panel.experiences[panel.people[i].experience], merge_claims(known)).position) < 1e-9);
    }
    CHECK(before.deepPairs.at(0).lean == Lean::support);   // B の仕様のほうが良い
    CHECK(after.deepPairs.at(0).lean == Lean::against);    // 仕様を入れ替えると逆になる
    CHECK(before.firstPairs.at(0).lean == Lean::against);  // 見た目だけなら A
}

TEST_CASE("an unreadable look is not scored as a dislike") {
    const auto panel = build_panel(bundled_personas(), 7);
    const auto params = EngagementParams{};
    const auto& person = panel.people.front();
    const auto claims = std::vector{helps("delight", 0.8)};
    const auto opinion = form_opinion(panel.experiences[person.experience], claims);
    const auto seen = first_look(person, card(claims), opinion, params);
    const auto unseen = first_look(person, card(claims, {}), opinion, params);
    CHECK(unseen.halfWidth > seen.halfWidth);
    CHECK(std::ranges::none_of(unseen.factors, [](const Factor& f) { return f.kind == FactorKind::look; }));
    FirstLookCard empty;
    CHECK_THROWS(first_look(person, empty, form_opinion(panel.experiences[person.experience], {}), params));
}

TEST_CASE("too few scenes leave the deep score empty") {
    const auto panel = build_panel(bundled_personas(), 7);
    auto candidates = crossed();
    candidates[0].reading.events.resize(2);
    candidates[1].reading.events.erase(candidates[1].reading.events.begin() + 1);  // 中核の遊びが書かれていない
    const auto result = analyze_engagement(panel, candidates, local_evaluator(panel.experiences), options());
    for (const auto& deeps : result.deeps)
        for (const auto& deep : deeps) CHECK(!deep || !deep->engagement);
    CHECK(result.deepPairs.empty());
    CHECK(!result.candidates[0].deepOfAll.has_value());
    CHECK(!result.candidates[0].curve.empty());  // 書かれている場面の曲線は出す。
    CHECK(std::ranges::find(result.candidates[1].missing, Phase::core) != result.candidates[1].missing.end());
}

TEST_CASE("the curve shows boredom, a loss that cannot be offset, and recovery") {
    const auto panel = build_panel(bundled_personas(), 7);
    const auto params = EngagementParams{};
    const auto run = [&](const SpecReading& reading, const PanelPerson& person) {
        const auto& lived = panel.experiences[person.experience];
        std::vector<Claim> first{helps("delight", 0.7)}, all = first;
        std::vector<PersonaOpinion> opinions;
        for (const auto& e : reading.events) {
            opinions.push_back(form_opinion(lived, e.claims));
            all.insert(all.end(), e.claims.begin(), e.claims.end());
        }
        const auto look = first_look(person, card(first), form_opinion(lived, first), params);
        return deep_look(person, look, reading, opinions, form_opinion(lived, merge_claims(all)), params);
    };
    const auto share = [&](const SpecReading& reading, const auto& test) {
        std::size_t hits = 0;
        for (const auto& person : panel.people) hits += test(run(reading, person)) ? 1 : 0;
        return static_cast<double>(hits) / static_cast<double>(panel.people.size());
    };
    SpecReading loop{{event(Phase::onboarding, {helps("delight", 0.5)})}};
    for (int i = 0; i < 6; ++i) loop.events.push_back(event(Phase::core, {helps("delight", 0.4)}, true));
    CHECK(share(loop, [](const DeepLook& d) { return d.curve.back().emotion == Emotion::boredom; }) > 0.5);

    auto gate = good_spec();
    gate.events.push_back(event(Phase::revisit, {harms("access", 0.95, Severity::exclusion)}));
    double drop = 0;
    for (const auto& person : panel.people) {
        const auto plain = run(good_spec(), person), refused = run(gate, person);
        CHECK(*refused.engagement < *plain.engagement);
        if (refused.curve.back().refused) CHECK(*refused.engagement <= 50 && refused.leave == refused.curve.size() - 1);
        drop += refused.curve.back().refused ? 1 : 0;
    }
    CHECK(drop > 0);

    SpecReading back{{event(Phase::onboarding, {harms("speed", 0.9), harms("access", 0.9)}), event(Phase::core, {harms("quality", 0.9), harms("delight", 0.8)}),
                      event(Phase::reward, {helps("delight", 0.9), helps("mastery", 0.9), helps("standing", 0.9)}),
                      event(Phase::revisit, {helps("novelty", 0.9), helps("delight", 0.9)})}};
    CHECK(share(back, [](const DeepLook& d) { return d.recover.has_value(); }) > 0.5);
}

TEST_CASE("the three conditions are compared on the same people") {
    const auto panel = build_panel(bundled_personas(), 7);
    const auto rows = compare_conditions(panel, crossed(), local_evaluator(panel.experiences), options());
    CHECK_EQ(rows.size(), 3u);
    CHECK(rows[0].mode == EngagementMode::first_only && rows[1].mode == EngagementMode::all_deep && rows[2].mode == EngagementMode::two_stage);
    CHECK_EQ(rows[0].cost.deepPeople, 0u);
    CHECK_EQ(rows[1].cost.deepPeople, panel.people.size());
    CHECK(rows[2].cost.deepPeople < rows[1].cost.deepPeople);
    CHECK_EQ(rows[1].missedKeen, 0u);
    // 見た目は弱いが遊ぶと良い B を好む人は、初見の選抜から漏れる。二段階の多数派は抜き取りで取り戻す。
    CHECK(rows[1].keen > 0);
    CHECK(rows[2].missedKeen > 0);
    const auto two = analyze_engagement(panel, crossed(), local_evaluator(panel.experiences), options(), EngagementMode::two_stage);
    const auto full = analyze_engagement(panel, crossed(), local_evaluator(panel.experiences), options(), EngagementMode::all_deep);
    std::size_t missed = 0;
    for (std::size_t i = 0; i < panel.people.size(); ++i) {
        const bool keen = *full.deeps[0][i]->engagement >= 70 || *full.deeps[1][i]->engagement >= 70;
        const auto route = two.selection.picks[i].route;
        if (keen && (route == Route::audit || route == Route::skipped)) ++missed;  // 抜き取りで偶然入った人は、拾えたと数えない。
    }
    CHECK_EQ(rows[2].missedKeen, missed);
    CHECK(rows[0].lean.at(0) == Lean::against);
    CHECK(rows[1].lean.at(0) == Lean::support);
    CHECK(rows[2].lean.at(0) == Lean::support);
}
DI_TEST_MAIN()
