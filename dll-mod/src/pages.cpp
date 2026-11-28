#include "pages.h"

#include <cstdio>
#include <filesystem>

#include "mod.h"

namespace scumapi::pages {

namespace {

std::string format_uptime(long long seconds) {
    const long long days = seconds / 86400;
    const long long hours = (seconds % 86400) / 3600;
    const long long mins = (seconds % 3600) / 60;
    const long long secs = seconds % 60;
    char buf[64];
    if (days > 0) {
        std::snprintf(buf, sizeof(buf), "%lldd %lldh %lldm %llds", days, hours, mins, secs);
    } else if (hours > 0) {
        std::snprintf(buf, sizeof(buf), "%lldh %lldm %llds", hours, mins, secs);
    } else {
        std::snprintf(buf, sizeof(buf), "%lldm %llds", mins, secs);
    }
    return buf;
}

std::string format_bytes(std::uintmax_t bytes) {
    const char* units[] = {"B", "KB", "MB", "GB"};
    double val = static_cast<double>(bytes);
    int unit = 0;
    while (val >= 1024.0 && unit < 3) {
        val /= 1024.0;
        ++unit;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f %s", val, units[unit]);
    return buf;
}

const char* kBaseStyle = R"CSS(
:root { color-scheme: dark; }
* { box-sizing: border-box; }
body { margin: 0; padding: 2rem; background: #0d1117; color: #c9d1d9;
       font-family: 'Segoe UI', system-ui, sans-serif; line-height: 1.5; }
.container { max-width: 900px; margin: 0 auto; }
h1 { color: #f0f6fc; font-size: 1.6rem; margin-bottom: 0.2rem; }
h2 { color: #f0f6fc; font-size: 1.2rem; margin-top: 2rem; border-bottom: 1px solid #21262d;
     padding-bottom: 0.4rem; }
.subtitle { color: #8b949e; margin-top: 0; }
.badge { display: inline-block; padding: 0.25rem 0.9rem; border-radius: 2rem; font-weight: 600;
         font-size: 0.95rem; }
.badge-online { background: #1a7f37; color: #fff; }
.badge-warn { background: #9e6a03; color: #fff; }
.badge-error { background: #cf222e; color: #fff; }
.card { background: #161b22; border: 1px solid #21262d; border-radius: 8px; padding: 1rem 1.4rem;
        margin: 1rem 0; }
table { border-collapse: collapse; width: 100%; margin: 0.5rem 0; }
td, th { padding: 0.45rem 0.7rem; text-align: left; border-bottom: 1px solid #21262d; }
th { color: #8b949e; font-weight: 600; font-size: 0.85rem; text-transform: uppercase; }
td:first-child { font-family: 'Cascadia Code', 'Consolas', monospace; color: #79c0ff; }
code, pre { font-family: 'Cascadia Code', 'Consolas', monospace; background: #0d1117;
            border: 1px solid #21262d; border-radius: 5px; }
code { padding: 0.1rem 0.4rem; font-size: 0.9em; }
pre { padding: 0.8rem 1rem; overflow-x: auto; font-size: 0.85rem; color: #a5d6ff; }
a { color: #58a6ff; text-decoration: none; }
a:hover { text-decoration: underline; }
.muted { color: #8b949e; }
.footer { margin-top: 3rem; color: #484f58; font-size: 0.85rem; }
)CSS";

std::string html_page(const std::string& title, const std::string& body, bool auto_refresh) {
    std::string out = "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                      "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                      "<title>";
    out += title;
    out += "</title><style>";
    out += kBaseStyle;
    out += "</style>";
    if (auto_refresh) {
        out += "<meta http-equiv=\"refresh\" content=\"15\">";
    }
    out += "</head><body><div class=\"container\">";
    out += body;
    out += "<p class=\"footer\" style=\"text-align:center; margin-top:2rem;\">"
           "made with &#10084;&#65039; by <a href=\"https://contestl.ink/go/hellbz\" target=\"_blank\" rel=\"noopener\">HellBz</a>, Claude-Code and SWE"
           " &middot; <a href=\"https://github.com/HellBz/SCUM-SQLite-Web-API\" target=\"_blank\" rel=\"noopener\">SCUM-SQLite-Web-API</a>"
           "</p>";
    out += "</div></body></html>";
    return out;
}

} // namespace

std::string status_page() {
    auto& st = state();
    const bool db_exists = std::filesystem::exists(st.config.resolved_db_path);

    std::string body;
    body += "<h1>SCUM SQLite Web-API</h1>";
    body += "<p class=\"subtitle\">in-process mod &middot; v" + std::string(kVersion) + "</p>";

    body += "<div class=\"card\">";
    body += "<span class=\"badge badge-online\">&#9679; ONLINE</span> ";
    body += db_exists ? "<span class=\"badge badge-online\">DB OK</span>"
                      : "<span class=\"badge badge-error\">DB MISSING</span>";
    body += "</div>";

    body += "<div class=\"card\"><table>";
    body += "<tr><th>Property</th><th>Value</th></tr>";
    body += "<tr><td>uptime</td><td>" + format_uptime(st.uptime_seconds()) + "</td></tr>";
    body += "<tr><td>started_at</td><td>" + st.started_at_iso() + "</td></tr>";
    body += "<tr><td>version</td><td>" + std::string(kVersion) + "</td></tr>";
    body += "<tr><td>queries_served</td><td>" + std::to_string(st.queries_total.load()) + "</td></tr>";
    body += "<tr><td>mcp_calls</td><td>" + std::to_string(st.mcp_calls_total.load()) + "</td></tr>";
    if (db_exists) {
        std::error_code ec;
        const auto size = std::filesystem::file_size(st.config.resolved_db_path, ec);
        if (!ec) {
            body += "<tr><td>db_size</td><td>" + format_bytes(size) + "</td></tr>";
        }
    }
    body += "<tr><td>mcp_endpoint</td><td>" +
            std::string(st.config.mcp_enabled ? "enabled at <code>/mcp</code>" : "disabled") + "</td></tr>";
    body += "</table></div>";

    body += "<div class=\"card\"><strong>Quick links:</strong> ";
    body += "<a href=\"/docs\">/docs</a> &middot; <a href=\"/status\">/status</a> &middot; ";
    body += "<a href=\"/ping\">/ping</a>";
    body += "<p class=\"muted\">Data endpoints require an API key. See <a href=\"/docs\">documentation</a>.</p>";
    body += "</div>";

    body += "<p class=\"footer\">auto-refreshes every 15s &middot; running inside the SCUM server process</p>";

    return html_page("SCUM SQLite Web-API", body, true);
}

std::string docs_page() {
    auto& st = state();
    const std::string base = "http://" + st.config.bind_ip + ":" + std::to_string(st.config.port);

    std::string body;
    body += "<h1>API Documentation</h1>";
    body += "<p class=\"subtitle\">SCUM SQLite Web-API v" + std::string(kVersion) +
            " &middot; read-only access to SCUM.db</p>";

    // --- Authentication ---
    body += "<h2>Authentication</h2><div class=\"card\">";
    body += "<p>Data endpoints require an API key. Keys are configured in <code>config.json</code> "
            "next to the mod (a random key is generated on first start). "
            "Send the key in one of these ways:</p>";
    body += "<pre>x-api-key: YOUR_KEY</pre>";
    body += "<pre>Authorization: Bearer YOUR_KEY</pre>";
    body += "<p class=\"muted\">or as query parameter <code>?api_key=YOUR_KEY</code> "
            "(handy for browser tests; headers are preferred).</p>";
    body += "<p>Public endpoints (no key): <code>/</code>, <code>/ping</code>, <code>/status</code>, "
            "<code>/docs</code> &mdash; they expose only non-sensitive status information.</p>";
    body += "</div>";

    // --- Endpoints ---
    body += "<h2>Endpoints</h2><div class=\"card\"><table>";
    body += "<tr><th>Endpoint</th><th>Method</th><th>Auth</th><th>Description</th></tr>";
    body += "<tr><td>/</td><td>GET</td><td>no</td><td>HTML status dashboard; answers JSON when "
            "requested with <code>Accept: application/json</code></td></tr>";
    body += "<tr><td>/ping</td><td>GET</td><td>no*</td><td>health check; extended info with valid key</td></tr>";
    body += "<tr><td>/status</td><td>GET</td><td>no*</td><td>JSON status; extended info with valid key</td></tr>";
    body += "<tr><td>/docs</td><td>GET</td><td>no</td><td>this documentation</td></tr>";
    body += "<tr><td>/query</td><td>GET/POST</td><td>yes</td><td>run a read-only SELECT query</td></tr>";
    body += "<tr><td>/tables</td><td>GET</td><td>yes</td><td>list all tables and views</td></tr>";
    body += "<tr><td>/schema</td><td>GET</td><td>yes</td><td>column info; all tables or "
            "<code>?table=name</code></td></tr>";
    body += "<tr><td>/mcp</td><td>POST</td><td>yes</td><td>Model Context Protocol endpoint</td></tr>";
    body += "</table></div>";

    // --- Query examples ---
    body += "<h2>Query Examples</h2><div class=\"card\">";
    body += "<p><strong>GET:</strong></p>";
    body += "<pre>curl \"" + base + "/query?sql=SELECT+*+FROM+user_profile+LIMIT+5\" \\\n"
            "  -H \"x-api-key: YOUR_KEY\"</pre>";
    body += "<p><strong>POST:</strong></p>";
    body += "<pre>curl -X POST \"" + base + "/query\" \\\n"
            "  -H \"Content-Type: application/json\" \\\n"
            "  -H \"x-api-key: YOUR_KEY\" \\\n"
            "  -d \"{\\\"query\\\": \\\"SELECT * FROM user_profile LIMIT 5\\\"}\"</pre>";
    body += "<p class=\"muted\">Only read-only statements (<code>SELECT</code>, <code>WITH</code>, "
            "<code>EXPLAIN</code>) are accepted. The database connection itself is opened in SQLite "
            "read-only mode, so writes are impossible even in case of a bug. "
            "BLOB columns are returned as <code>{\"$blob_base64\": \"...\"}</code>. "
            "Rows are capped at the configured <code>max_rows</code>.</p>";
    body += "<p><strong>Response shape:</strong></p>";
    body += "<pre>{\n  \"rows\": [ {\"id\": 1, ...} ],\n  \"count\": 5,\n  \"truncated\": false,\n"
            "  \"api_key\": \"default\"\n}</pre>";
    body += "</div>";

    // --- MCP ---
    body += "<h2>MCP (Model Context Protocol)</h2><div class=\"card\">";
    if (st.config.mcp_enabled) {
        body += "<p>The MCP endpoint implements the Streamable HTTP transport at "
                "<code>" + base + "/mcp</code> (POST, plain JSON responses; no SSE). "
                "Authentication uses the same API keys.</p>";
        body += "<p><strong>Client configuration example:</strong></p>";
        body += "<pre>{\n  \"mcpServers\": {\n    \"scum-db\": {\n"
                "      \"url\": \"" + base + "/mcp\",\n"
                "      \"headers\": { \"x-api-key\": \"YOUR_KEY\" }\n"
                "    }\n  }\n}</pre>";
        body += "<p><strong>Exposed tools:</strong></p><table>";
        body += "<tr><th>Tool</th><th>Description</th></tr>";
        body += "<tr><td>query_database</td><td>run a read-only SQL SELECT (arg: sql)</td></tr>";
        body += "<tr><td>list_tables</td><td>list all tables and views</td></tr>";
        body += "<tr><td>describe_table</td><td>column layout of one table (arg: table)</td></tr>";
        body += "</table>";
        body += "<p class=\"muted\">The resource <code>scumdb://schema</code> exposes the full "
                "database schema as text - useful as LLM context.</p>";
    } else {
        body += "<p>MCP is disabled in config.json (<code>mcp_enabled = false</code>).</p>";
    }
    body += "</div>";

    // --- Security ---
    body += "<h2>Security Notes</h2><div class=\"card\">";
    body += "<ul>";
    body += "<li>Traffic is plain HTTP. When binding to anything other than <code>127.0.0.1</code>, "
            "consider a firewall rule or reverse proxy with TLS.</li>";
    body += "<li>Every query is logged to <code>logs/queries.log</code> with its key label.</li>";
    body += "<li>Requests with a browser <code>Origin</code> header that does not match the bind "
            "address are rejected (DNS-rebinding protection).</li>";
    body += "</ul></div>";

    body += "<p class=\"footer\"><a href=\"/\">&larr; back to status</a></p>";

    return html_page("API Docs - SCUM SQLite Web-API", body, false);
}

} // namespace scumapi::pages
