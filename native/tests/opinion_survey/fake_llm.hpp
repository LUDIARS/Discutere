#pragma once
// 決まった応答を返す LLM。prompt の「作るもの」から、どの段の問い合わせかを見分ける。
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "base/json.hpp"
#include "base/strings.hpp"
#include "opinion_survey/types.hpp"
#include "persona_engine/llm/client.hpp"

namespace di::test::survey {

inline Json design_json() {
    return parse_json_or_throw(R"JSON({
 "axes":[
  {"id":"depth","label":"天井の深さ","low":"浅い","high":"深い","statusQuo":0.5,"why":"負担と希少さの釣り合い","stakes":[{"concern":"cost","effect":-0.8},{"concern":"delight","effect":0.2}]},
  {"id":"carry","label":"引き継ぎ","low":"なし","high":"あり","statusQuo":-1,"why":"次へ持ち越せるか","stakes":[{"concern":"continuity","effect":0.6}]}],
 "segments":[
  {"id":"light","label":"たまに遊ぶ人","share":0.6,"profile":{"novelty":-0.2,"social":0.4,"attachment":0,"involvement":-0.6,"goal":-0.5,"experience":0}},
  {"id":"core","label":"やり込む人","share":0.4,"profile":{"novelty":0.3,"social":-0.2,"attachment":0.3,"involvement":0.8,"goal":0.6,"experience":0.1}}],
 "policies":[
  {"id":"shallow","label":"天井を浅くする","levels":{"depth":-0.5,"carry":-1},"optional":0,"sideEffects":[{"label":"先に引いた人の投資が目減りする","segment":"core","strength":0.6}]},
  {"id":"carryover","label":"引き継ぎを足す","levels":{"depth":0.5,"carry":1},"optional":0,"sideEffects":[{"label":"引く勢いが落ちる","segment":"all","strength":0.2}]},
  {"id":"deeper","label":"天井を深くする","levels":{"depth":1,"carry":-1},"optional":0,"sideEffects":[{"label":"負担が増える","segment":"light","strength":0.8}]}]})JSON");
}

/** 偽の案と、本物の写しにある関心の一部。 */
inline std::vector<opinion_survey::ConcernInfo> known_concerns() {
    return {{"cost", "出費・手間", "値段、課金の圧"}, {"delight", "楽しさ・没入", "面白さ"}, {"continuity", "慣れ・積み上げ", "育てたもの"}};
}

inline Json rules_json() {
    return parse_json_or_throw(R"JSON({"rules":[
 {"segment":"light","axis":"depth","pull":-1.4,"spread":0.4,"basis":"learned"},
 {"segment":"light","axis":"carry","pull":1.0,"spread":0.4,"basis":"learned"},
 {"segment":"core","axis":"depth","pull":-0.8,"spread":0.5,"basis":"play"},
 {"segment":"core","axis":"carry","pull":0.9,"spread":0.5,"basis":"guess"}]})JSON");
}

/** 順番は案と変えてある。net は 浅く +60 / 引き継ぎ +25 / 深く -10。 */
inline Json split_json() {
    return parse_json_or_throw(R"JSON({"splits":[
 {"id":"deeper","shares":[20,20,30,20,10]},
 {"id":"shallow","shares":[5,5,20,40,30]},
 {"id":"carryover","shares":[10,15,25,30,20]}]})JSON");
}

/**
 * 出そうな反応。順番は案と変えてある。人数で見ると 浅く = はっきりしない (+15) / 引き継ぎ = 反対寄り (-30) / 深く = 反対寄り (-40)。
 * 浅くは、自分から言う人だけで見ると賛成寄り。反対だが使う人 10%、賛成だが使わない人 15%、自分からは言わない人 60%、
 * 中身を読んでいない人 55%、全部読んだ人 15% (賛成寄り)。
 */
inline Json reactions_json() {
    return parse_json_or_throw(R"JSON({"reactions":[
 {"id":"carryover","items":[
  {"text":"引き継げるなら急いで引かなくなるな","who":"毎回引く人","about":"引く勢い","stance":-1,"share":40,"loud":"asked","act":"same","read":"glance"},
  {"text":"どうせ次で渋くするんでしょ","who":"長く遊んでいる人","about":"運営への不信 (施策の中身ではない)","stance":-2,"share":10,"loud":"loud","act":"same","read":"none"},
  {"text":"ふーん","who":"たまに遊ぶ人","about":"関心がない","stance":0,"share":30,"loud":"silent","act":"same","read":"none"},
  {"text":"途中でやめても無駄にならないのは良い","who":"少しだけ引く人","about":"引き継ぎ","stance":1,"share":20,"loud":"silent","act":"use","read":"full"}]},
 {"id":"shallow","items":[
  {"text":"先月天井まで引いたのに","who":"直前に引いた人","about":"自分の出費","stance":-2,"share":10,"loud":"loud","act":"use","read":"glance"},
  {"text":"やっと下がるのか、助かる","who":"少しだけ課金する人","about":"天井の回数","stance":2,"share":20,"loud":"loud","act":"use","read":"glance"},
  {"text":"へえ、そうなんだ","who":"たまに遊ぶ人","about":"告知を流し読み","stance":0,"share":45,"loud":"silent","act":"same","read":"none"},
  {"text":"どうせまた渋くなるでしょ","who":"長く遊んでいる人","about":"運営への不信 (施策の中身ではない)","stance":-1,"share":10,"loud":"asked","act":"same","read":"none"},
  {"text":"いいと思うけど今は引かない","who":"課金しない人","about":"天井","stance":1,"share":15,"loud":"silent","act":"same","read":"full"}]},
 {"id":"deeper","items":[
  {"text":"さすがに無理","who":"たまに遊ぶ人","about":"負担","stance":-2,"share":30,"loud":"loud","act":"leave","read":"glance"},
  {"text":"引く回数が増えるだけでは","who":"少しだけ課金する人","about":"負担","stance":-1,"share":25,"loud":"asked","act":"same","read":"full"},
  {"text":"よく分からない","who":"始めたばかりの人","about":"読んでいない","stance":0,"share":30,"loud":"silent","act":"same","read":"none"},
  {"text":"持っている価値が上がるなら歓迎","who":"すでに持っている人","about":"希少さ","stance":1,"share":15,"loud":"asked","act":"same","read":"full"}]}]})JSON");
}

class FakeLlm : public persona_engine::LLMClient {
public:
    /** 段ごとに応答を差し替える ("design" "rules" "tags" "split" "writing" "reactions")。 */
    std::map<std::string, std::function<std::string(const std::string&)>> override_;
    std::vector<std::string> stages;
    std::vector<persona_engine::LLMInvokeArgs> calls;

    persona_engine::LLMResult invoke(const persona_engine::LLMInvokeArgs& args) override {
        std::function<std::string(const std::string&)> custom;
        std::string stage;
        {
            std::lock_guard lock(m_);
            stage = stage_of(args.prompt);
            stages.push_back(stage);
            calls.push_back(args);
            if (override_.contains(stage)) custom = override_[stage];
        }
        if (custom) {
            auto text = custom(args.prompt);
            return text.empty() ? persona_engine::LLMResult::failure("落ちている") : persona_engine::LLMResult::success(text);
        }
        persona_engine::TokenUsage usage;
        usage.cost_usd = 0.01;
        return persona_engine::LLMResult::success("```json\n" + json_stringify(reply(stage, args.prompt)) + "\n```", usage);
    }

    static std::size_t count(const std::string& text, const std::string& needle) {
        std::size_t n = 0;
        for (std::size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) ++n;
        return n;
    }

private:
    static std::string stage_of(const std::string& prompt) {
        for (const auto& [key, stage] : std::vector<std::pair<std::string, std::string>>{
                 {"{\"axes\":", "design"},
                 {"{\"rules\":", "rules"},
                 {"{\"tags\":", "tags"},
                 {"{\"splits\":", "split"},
                 {"{\"reactions\":", "reactions"},
                 {"{\"opinions\":", "writing"}})
            if (str::contains(prompt, key)) return stage;
        return "unknown";
    }
    static Json reply(const std::string& stage, const std::string& prompt) {
        if (stage == "design") return design_json();
        if (stage == "rules") return rules_json();
        if (stage == "split") return split_json();
        if (stage == "reactions") return reactions_json();
        Json items = Json::array();
        for (std::size_t i = 1; i <= 40 && str::contains(prompt, "[" + std::to_string(i) + "] "); ++i) {
            if (stage == "tags") items.push_back({{"n", i}, {"axis", "depth"}, {"pull", -0.8}, {"mood", -0.2}});
            if (stage == "writing") items.push_back({{"n", i}, {"text", "意見その" + std::to_string(i)}});
        }
        if (stage == "tags") return {{"tags", items}};
        return {{"opinions", items}, {"proposals", Json::array({{{"title", "天井を少し浅くする"}, {"body", "まず期間を限って試す。"}}})}};
    }
    std::mutex m_;
};

} // namespace di::test::survey
