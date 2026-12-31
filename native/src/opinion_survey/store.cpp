#include "opinion_survey/store.hpp"

#include "base/time.hpp"
#include "flow/db/connection.hpp"

namespace di::opinion_survey {
namespace {

/** DB の JSON 列も外部入力として上限つきで読む。 */
Json column(const sql::Row& row, std::string_view name) {
    const auto text = row.opt_str(name);
    if (!text) return nullptr;
    return parse_json(*text, {8u << 20, 400'000, 32}).value_or(Json(nullptr));
}

std::string table(SurveyKind kind) { return kind == SurveyKind::engagement ? "opinion_engagement" : "opinion_survey"; }

} // namespace

void insert_survey(const SurveyRow& row, SurveyKind kind) {
    const auto now = time::now_ms();
    flow::db::get_flow_db()->run(
        "INSERT INTO " + table(kind) + " (id, topic, status, request_json, plan_json, created_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?)",
        {row.id, row.topic, row.status, json_stringify(row.request), row.plan.is_null() ? sql::Value() : sql::Value(json_stringify(row.plan)),
         now, now});
}

std::optional<SurveyRow> get_survey(const std::string& id, SurveyKind kind) {
    const auto row = flow::db::get_flow_db()->get("SELECT * FROM " + table(kind) + " WHERE id = ?", {id});
    if (!row) return std::nullopt;
    return SurveyRow{row->str("id"),          row->str("topic"),          row->str("status"),      column(*row, "request_json"),
                     column(*row, "plan_json"), column(*row, "input_json"), column(*row, "result_json"), row->str("error"),
                     row->i64("created_at"),  row->i64("updated_at")};
}

bool update_survey(const std::string& id, const SurveyChange& change, const std::vector<std::string>& expected,
                   SurveyKind kind) {
    std::string sql = "UPDATE " + table(kind) + " SET updated_at = ?";
    std::vector<sql::Value> values{time::now_ms()};
    const auto set = [&](const char* name, std::string value) {
        sql += std::string(", ") + name + " = ?";
        values.emplace_back(std::move(value));
    };
    if (change.status) set("status", *change.status);
    if (change.plan) set("plan_json", json_stringify(*change.plan));
    if (change.input) set("input_json", json_stringify(*change.input));
    if (change.result) set("result_json", json_stringify(*change.result));
    if (change.error) set("error", *change.error);
    sql += " WHERE id = ?";
    values.emplace_back(id);
    if (!expected.empty()) {
        sql += " AND status IN (";
        for (std::size_t i = 0; i < expected.size(); ++i) {
            sql += i ? ",?" : "?";
            values.emplace_back(expected[i]);
        }
        sql += ")";
    }
    return flow::db::get_flow_db()->run(sql, sql::Params(std::move(values))).changes > 0;
}

std::vector<SurveySummary> list_surveys(int limit, SurveyKind kind) {
    std::vector<SurveySummary> out;
    for (const auto& row : flow::db::get_flow_db()->all(
             "SELECT id, topic, status, updated_at FROM " + table(kind) + " ORDER BY created_at DESC, id LIMIT ?", {limit}))
        out.push_back({row.str("id"), row.str("topic"), row.str("status"), row.i64("updated_at")});
    return out;
}

bool delete_survey(const std::string& id, SurveyKind kind) {
    return flow::db::get_flow_db()->run("DELETE FROM " + table(kind) + " WHERE id = ?", {id}).changes > 0;
}

} // namespace di::opinion_survey
