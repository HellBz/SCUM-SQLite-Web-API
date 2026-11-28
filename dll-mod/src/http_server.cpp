#include "http_server.h"

#include <filesystem>

#include "../third_party/httplib.h"
#include "../third_party/json.hpp"
#include "db.h"
#include "mcp.h"
#include "mod.h"
#include "pages.h"

namespace scumapi::http {

using nlohmann::json;

namespace {

httplib::Server* g_server = nullptr;

// --- helpers ---------------------------------------------------------------

void send_json(httplib::Response& res, const json& j, int status = 200) {
    res.status = status;
    res.set_content(j.dump(), "application/json; charset=utf-8");
}

void send_error(httplib::Response& res, int status, const std::string& message) {
    send_json(res, json{{"error", message}, {"status", status}}, status);
}

// Extracts the API key from the request: x-api-key header, Bearer token, or
// api_key query parameter. Returns empty string when absent.
std::string extract_key(const httplib::Request& req) {
    if (req.has_header("x-api-key")) {
        return req.get_header_value("x-api-key");
    }
    if (req.has_header("Authorization")) {
        const std::string auth = req.get_header_value("Authorization");
        if (auth.rfind("Bearer ", 0) == 0) {
            return auth.substr(7);
        }
    }
    if (req.has_param("api_key")) {
        return req.get_param_value("api_key");
    }
    return "";
}

// Returns the key label if the request carries a valid key, otherwise
// std::nullopt and (if respond is set) writes a 403 response.
std::optional<std::string> check_auth(const httplib::Request& req, httplib::Response& res,
                                      bool respond = true) {
    auto& keys = state().config.api_keys;
    const std::string key = extract_key(req);
    const auto it = keys.find(key);
    if (!key.empty() && it != keys.end()) {
        return it->second;
    }
    if (respond) {
        send_error(res, 403,
                   "Invalid or missing API key. Send it as 'x-api-key' header, "
                   "'Authorization: Bearer' or '?api_key=' parameter. Keys are managed in the "
                   "mod's config.json.");
    }
    return std::nullopt;
}

std::string db_path_str() { return state().config.resolved_db_path.string(); }

// Executes a SELECT query endpoint flow shared by GET and POST /query.
void handle_query(const std::string& sql, const std::string& key_label, httplib::Response& res) {
    if (sql.empty()) {
        send_error(res, 400, "missing SQL query");
        return;
    }
    if (!db::is_read_only_query(sql)) {
        send_error(res, 403, "Only read-only queries (SELECT/WITH/EXPLAIN) are allowed.");
        return;
    }

    auto& cfg = state().config;
    auto result = db::run_query(db_path_str(), sql, cfg.max_rows);
    if (!result.ok) {
        send_error(res, result.error_status, result.error);
        return;
    }

    state().queries_total.fetch_add(1);
    if (cfg.log_queries) {
        state().logger.log_query(key_label, sql);
    }

    json out;
    out["rows"] = result.rows;
    out["count"] = result.rows.size();
    out["truncated"] = cfg.max_rows > 0 && static_cast<int>(result.rows.size()) >= cfg.max_rows;
    out["api_key"] = key_label;
    send_json(res, out);
}

// Origin header check against DNS rebinding: browsers always send Origin on
// cross-origin requests; non-browser clients usually omit it. We only accept
// origins whose host matches the bind address or localhost.
bool origin_allowed(const httplib::Request& req) {
    if (!req.has_header("Origin")) {
        return true;
    }
    std::string origin = req.get_header_value("Origin");
    // Strip scheme.
    const auto scheme_end = origin.find("://");
    if (scheme_end != std::string::npos) {
        origin = origin.substr(scheme_end + 3);
    }
    // Strip port and path.
    const auto slash = origin.find('/');
    if (slash != std::string::npos) {
        origin = origin.substr(0, slash);
    }
    const auto colon = origin.find(':');
    if (colon != std::string::npos && origin.front() != '[') {
        origin = origin.substr(0, colon);
    }
    const std::string& bind = state().config.bind_ip;
    return origin == "localhost" || origin == "127.0.0.1" || origin == "[::1]" || origin == "::1" ||
           origin == bind;
}

} // namespace

void run_server() {
    auto& st = state();
    auto& cfg = st.config;

    httplib::Server svr;
    g_server = &svr;

    svr.set_payload_max_length(1024 * 1024); // 1 MiB - plenty for SQL text
    svr.set_read_timeout(30, 0);
    svr.set_write_timeout(30, 0);

    // Never let an exception escape into a worker thread of the game process.
    svr.set_exception_handler([](const httplib::Request&, httplib::Response& res,
                                 std::exception_ptr ep) {
        std::string what = "unknown";
        try {
            if (ep) std::rethrow_exception(ep);
        } catch (const std::exception& e) {
            what = e.what();
        } catch (...) {
        }
        state().logger.error("exception in HTTP handler: " + what);
        send_error(res, 500, "internal error");
    });

    // DNS-rebinding protection.
    svr.set_pre_routing_handler([](const httplib::Request& req, httplib::Response& res) {
        if (!origin_allowed(req)) {
            send_error(res, 403, "Forbidden origin.");
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });

    // --- public endpoints ---

    svr.Get("/", [](const httplib::Request& req, httplib::Response& res) {
        // Content negotiation: HTML dashboard by default; JSON when the client
        // explicitly asks for it via 'Accept: application/json'.
        // (/status and /ping always answer pure JSON regardless.)
        const std::string accept = req.get_header_value("Accept");
        if (accept.find("application/json") == std::string::npos) {
            res.set_content(pages::status_page(), "text/html; charset=utf-8");
            return;
        }
        auto& st2 = state();
        json info;
        info["status"] = "ok";
        info["service"] = "scum-sqlite-web-api";
        info["version"] = kVersion;
        info["uptime_seconds"] = st2.uptime_seconds();
        info["started_at"] = st2.started_at_iso();
        info["db_exists"] = std::filesystem::exists(st2.config.resolved_db_path);
        info["queries_total"] = st2.queries_total.load();
        info["mcp_enabled"] = st2.config.mcp_enabled;
        info["endpoints"] = json::array({"/ping", "/status", "/docs", "/query", "/tables", "/schema", "/mcp"});
        send_json(res, info);
    });

    svr.Get("/docs", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(pages::docs_page(), "text/html; charset=utf-8");
    });

    svr.Get("/ping", [](const httplib::Request& req, httplib::Response& res) {
        json info;
        info["status"] = "ok";
        info["db_exists"] = std::filesystem::exists(state().config.resolved_db_path);

        httplib::Response dummy;
        if (auto label = check_auth(req, dummy, false)) {
            info["db_path"] = db_path_str();
            info["uptime_seconds"] = state().uptime_seconds();
            info["version"] = kVersion;
            info["requested_by"] = *label;
        }
        send_json(res, info);
    });

    svr.Get("/status", [](const httplib::Request& req, httplib::Response& res) {
        auto& st2 = state();
        json info;
        info["status"] = "ok";
        info["version"] = kVersion;
        info["uptime_seconds"] = st2.uptime_seconds();
        info["started_at"] = st2.started_at_iso();
        info["db_exists"] = std::filesystem::exists(st2.config.resolved_db_path);
        info["queries_total"] = st2.queries_total.load();
        info["mcp_calls_total"] = st2.mcp_calls_total.load();
        info["mcp_enabled"] = st2.config.mcp_enabled;

        std::error_code ec;
        const auto size = std::filesystem::file_size(st2.config.resolved_db_path, ec);
        if (!ec) info["db_size_bytes"] = size;

        httplib::Response dummy;
        if (check_auth(req, dummy, false)) {
            info["db_path"] = db_path_str();
            info["bind_ip"] = st2.config.bind_ip;
            info["port"] = st2.config.port;
        }
        send_json(res, info);
    });

    // --- authenticated data endpoints ---

    svr.Get("/query", [](const httplib::Request& req, httplib::Response& res) {
        const auto label = check_auth(req, res);
        if (!label) return;
        if (!req.has_param("sql")) {
            send_error(res, 400, "missing 'sql' query parameter");
            return;
        }
        handle_query(req.get_param_value("sql"), *label, res);
    });

    svr.Post("/query", [](const httplib::Request& req, httplib::Response& res) {
        const auto label = check_auth(req, res);
        if (!label) return;
        std::string sql;
        try {
            const json body = json::parse(req.body);
            sql = body.value("query", "");
        } catch (const std::exception&) {
            send_error(res, 400, "invalid JSON body - expected {\"query\": \"SELECT ...\"}");
            return;
        }
        handle_query(sql, *label, res);
    });

    svr.Get("/tables", [](const httplib::Request& req, httplib::Response& res) {
        const auto label = check_auth(req, res);
        if (!label) return;
        json out;
        out["tables"] = db::list_tables(db_path_str());
        send_json(res, out);
    });

    svr.Get("/schema", [](const httplib::Request& req, httplib::Response& res) {
        const auto label = check_auth(req, res);
        if (!label) return;
        json out;
        if (req.has_param("table")) {
            const std::string table = req.get_param_value("table");
            if (!db::table_exists(db_path_str(), table)) {
                send_error(res, 404, "table not found (or invalid name): " + table);
                return;
            }
            out["table"] = table;
            out["columns"] = db::describe_table(db_path_str(), table);
        } else {
            json all = json::object();
            for (const auto& t : db::list_tables(db_path_str())) {
                const std::string name = t.value("name", "");
                if (!name.empty()) {
                    all[name] = db::describe_table(db_path_str(), name);
                }
            }
            out["tables"] = all;
        }
        send_json(res, out);
    });

    // --- MCP endpoint ---

    svr.Post("/mcp", [](const httplib::Request& req, httplib::Response& res) {
        if (!state().config.mcp_enabled) {
            send_error(res, 404, "MCP endpoint is disabled in config.json");
            return;
        }
        const auto label = check_auth(req, res);
        if (!label) return;

        auto response = mcp::handle_message(req.body);
        if (!response.has_value()) {
            // Notification accepted: 202 with no body, per MCP spec.
            res.status = 202;
            res.set_content("", "application/json");
            return;
        }
        send_json(res, *response);
    });

    svr.Get("/mcp", [](const httplib::Request&, httplib::Response& res) {
        // No SSE stream offered at this endpoint (spec-compliant).
        send_error(res, 405, "This MCP endpoint does not offer an SSE stream. Use POST.");
    });

    // --- fallback ---

    svr.set_error_handler([](const httplib::Request&, httplib::Response& res) {
        // httplib invokes this for EVERY response with status >= 400, including
        // errors our own handlers already answered with a proper JSON body.
        // Only fill in a body when the handler left it empty (e.g. unmatched routes).
        if (res.body.empty()) {
            send_error(res, res.status,
                       res.status == 404 ? "not found - see /docs for available endpoints"
                                         : "request failed");
        }
    });

    st.logger.info("HTTP server starting on " + cfg.bind_ip + ":" + std::to_string(cfg.port));
    st.http_running.store(true);
    const bool ok = svr.listen(cfg.bind_ip, cfg.port);
    st.http_running.store(false);
    g_server = nullptr;

    if (!ok) {
        st.logger.error("HTTP server failed to bind " + cfg.bind_ip + ":" +
                        std::to_string(cfg.port) + " (port in use or invalid bind_ip?)");
    } else {
        st.logger.info("HTTP server stopped");
    }
}

void stop_server() {
    if (g_server) {
        g_server->stop();
    }
}

} // namespace scumapi::http
