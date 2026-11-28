#include "mcp.h"

#include "db.h"
#include "mod.h"

namespace scumapi::mcp {

using nlohmann::json;

namespace {

constexpr const char* kProtocolVersionDefault = "2025-06-18";

json make_error(const json& id, int code, const std::string& message) {
    return json{{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}

json make_result(const json& id, const json& result) {
    return json{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

// Wraps a payload as MCP tool-call content (text representation + structured content).
json tool_response(const json& payload) {
    return json{
        {"content", json::array({json{{"type", "text"}, {"text", payload.dump(2)}}})},
        {"structuredContent", payload},
        {"isError", false},
    };
}

json tool_error(const std::string& message) {
    return json{
        {"content", json::array({json{{"type", "text"}, {"text", message}}})},
        {"isError", true},
    };
}

std::string db_path() { return state().config.resolved_db_path.string(); }

json run_select(const std::string& sql) {
    auto& cfg = state().config;
    if (!db::is_read_only_query(sql)) {
        return tool_error("Only read-only queries (SELECT/WITH/EXPLAIN) are allowed.");
    }
    auto res = db::run_query(db_path(), sql, cfg.max_rows);
    if (!res.ok) {
        return tool_error("Query failed: " + res.error);
    }
    json payload;
    payload["rows"] = res.rows;
    payload["count"] = res.rows.size();
    payload["truncated"] = cfg.max_rows > 0 && static_cast<int>(res.rows.size()) >= cfg.max_rows;
    return tool_response(payload);
}

json handle_tool_call(const json& params) {
    const std::string name = params.value("name", "");
    const json args = params.contains("arguments") && params["arguments"].is_object()
                          ? params["arguments"]
                          : json::object();

    if (name == "query_database") {
        const std::string sql = args.value("sql", "");
        if (sql.empty()) {
            return tool_error("missing required argument: sql");
        }
        return run_select(sql);
    }
    if (name == "list_tables") {
        json payload;
        payload["tables"] = db::list_tables(db_path());
        return tool_response(payload);
    }
    if (name == "describe_table") {
        const std::string table = args.value("table", "");
        if (table.empty()) {
            return tool_error("missing required argument: table");
        }
        if (!db::table_exists(db_path(), table)) {
            return tool_error("table not found (or invalid name): " + table);
        }
        json payload;
        payload["table"] = table;
        payload["columns"] = db::describe_table(db_path(), table);
        return tool_response(payload);
    }
    return tool_error("unknown tool: " + name);
}

json tools_list() {
    json tools = json::array();

    tools.push_back({
        {"name", "query_database"},
        {"description",
         "Run a read-only SQL query (SELECT/WITH/EXPLAIN) against the live SCUM.db of this SCUM "
         "server. Returns rows as JSON. BLOBs are base64-encoded. Rows are capped by server "
         "config. Use list_tables/describe_table or the scumdb://schema resource first if you "
         "do not know the schema."},
        {"inputSchema",
         {{"type", "object"},
          {"properties",
           {{"sql", {{"type", "string"}, {"description", "The SQL SELECT statement to execute"}}}}},
          {"required", json::array({"sql"})}}},
    });

    tools.push_back({
        {"name", "list_tables"},
        {"description", "List all tables and views in the SCUM.db database."},
        {"inputSchema", {{"type", "object"}, {"properties", json::object()}}},
    });

    tools.push_back({
        {"name", "describe_table"},
        {"description",
         "Show the column layout (name, type, notnull, primary key) of one table in SCUM.db."},
        {"inputSchema",
         {{"type", "object"},
          {"properties",
           {{"table",
             {{"type", "string"},
              {"description", "Table name (letters, digits and underscores only)"}}}}},
          {"required", json::array({"table"})}}},
    });

    return tools;
}

json build_schema_text() {
    // Full schema as compact text - intended as LLM context.
    std::string text;
    const auto tables = db::list_tables(db_path());
    for (const auto& t : tables) {
        const std::string name = t.value("name", "");
        text += t.value("type", "table") + " " + name + ":\n";
        const auto cols = db::describe_table(db_path(), name);
        for (const auto& c : cols) {
            text += "  - " + c.value("name", "") + " " + c.value("type", "");
            if (c.value("primary_key", false)) text += " PRIMARY KEY";
            if (c.value("notnull", false)) text += " NOT NULL";
            text += "\n";
        }
        text += "\n";
    }
    return text;
}

} // namespace

std::optional<json> handle_message(const std::string& body) {
    json req;
    try {
        req = json::parse(body);
    } catch (const std::exception&) {
        return make_error(nullptr, -32700, "parse error: invalid JSON");
    }

    // Notifications have no "id" - they must not be answered.
    const bool is_notification = !req.contains("id");
    const json id = is_notification ? nullptr : req["id"];

    if (!req.is_object() || req.value("jsonrpc", "") != "2.0" || !req.contains("method")) {
        if (is_notification) return std::nullopt;
        return make_error(id, -32600, "invalid request: not a JSON-RPC 2.0 message");
    }

    const std::string method = req.value("method", "");
    const json params = req.contains("params") ? req["params"] : json::object();

    // --- notifications ---
    if (method.rfind("notifications/", 0) == 0) {
        return std::nullopt; // acknowledged, nothing to do
    }

    if (is_notification) {
        return std::nullopt;
    }

    state().mcp_calls_total.fetch_add(1);

    // --- lifecycle ---
    if (method == "initialize") {
        // Echo the client's protocol version if it looks like a date-version, else default.
        std::string version = kProtocolVersionDefault;
        if (params.contains("protocolVersion") && params["protocolVersion"].is_string()) {
            const std::string client_version = params["protocolVersion"].get<std::string>();
            if (!client_version.empty()) {
                version = client_version;
            }
        }
        json result;
        result["protocolVersion"] = version;
        result["capabilities"] = {
            {"tools", {{"listChanged", false}}},
            {"resources", {{"subscribe", false}, {"listChanged", false}}},
        };
        result["serverInfo"] = {
            {"name", "scum-sqlite-web-api"},
            {"version", std::string(kVersion)},
            {"title", "SCUM SQLite Web-API"},
        };
        result["instructions"] =
            "Read-only access to the live SCUM.db of a SCUM game server. Use list_tables and "
            "describe_table (or the scumdb://schema resource) to learn the schema, then run "
            "queries with query_database. Only SELECT/WITH/EXPLAIN statements are accepted.";
        return make_result(id, result);
    }

    if (method == "ping") {
        return make_result(id, json::object());
    }

    // --- tools ---
    if (method == "tools/list") {
        return make_result(id, json{{"tools", tools_list()}});
    }

    if (method == "tools/call") {
        if (!params.contains("name") || !params["name"].is_string()) {
            return make_error(id, -32602, "invalid params: missing tool name");
        }
        return make_result(id, handle_tool_call(params));
    }

    // --- resources ---
    if (method == "resources/list") {
        json resources = json::array();
        resources.push_back({
            {"uri", "scumdb://schema"},
            {"name", "SCUM.db schema"},
            {"title", "Full database schema of SCUM.db"},
            {"mimeType", "text/plain"},
            {"description", "Tables and column layouts of the live SCUM.db, as compact text."},
        });
        return make_result(id, json{{"resources", resources}});
    }

    if (method == "resources/read") {
        const std::string uri = params.value("uri", "");
        if (uri != "scumdb://schema") {
            return make_error(id, -32602, "unknown resource: " + uri);
        }
        json contents = json::array();
        contents.push_back({
            {"uri", uri},
            {"mimeType", "text/plain"},
            {"text", build_schema_text()},
        });
        return make_result(id, json{{"contents", contents}});
    }

    if (method == "prompts/list") {
        return make_result(id, json{{"prompts", json::array()}});
    }

    return make_error(id, -32601, "method not found: " + method);
}

} // namespace scumapi::mcp
