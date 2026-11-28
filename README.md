# SCUM SQLite Web-API

Read-only HTTP + MCP access to the live **SCUM.db** of a running SCUM dedicated server —
as a self-contained **UE4SS mod DLL** that runs *inside* the server process.
No separate program, no Python, no runtime dependencies.

![Status dashboard](docs/screenshots/dashboard.png)

> Looking for the original Python/FastAPI version? It is preserved on the
> [`legacy-python`](../../tree/legacy-python) branch. The DLL mod on `master` is the
> current, recommended implementation.

---

## DLL mod — features

- **In-process**: loaded by UE4SS as a mod, no separate program, starts with the server
- **Read-only** SQLite access (connection-level `SQLITE_OPEN_READONLY` — writes are impossible)
- **Config file** (`config.json`): bind IP, port, API keys, DB path, row cap — generated on first start with a random API key
- **Status dashboard** at `/` with uptime, DB state and live counters (auto-refreshing)
- **Documentation page** at `/docs` with examples adapted to your configured IP/port
- **REST endpoints**: `/query` (GET/POST), `/tables`, `/schema`, `/ping`, `/status`
- **MCP endpoint** at `/mcp` (Model Context Protocol, Streamable HTTP transport) so AI agents can query the database natively
- **Query logging** with key labels to `logs/queries.log`
- **Security**: multi-key auth (`x-api-key`, `Bearer` or `?api_key=`), DNS-rebinding protection, SELECT/WITH/EXPLAIN-only validation, busy-retry, row cap, static linking (no runtime dependencies)

## Screenshots

| Documentation page (built-in, auto-adapts to your config) | JSON status endpoint |
|---|---|
| ![API documentation](docs/screenshots/documentation.png) | ![JSON status](docs/screenshots/status-json.png) |

## Requirements

- Windows SCUM dedicated server with [UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) 3.x installed
- No other runtime dependencies — the DLL is statically linked

## Installation (server)

1. Stop the server (only required because the mod loads at startup — copying files is safe anytime).
2. Copy the mod folder into your server's UE4SS mods directory:

   ```
   <server>\SCUM\Binaries\Win64\ue4ss\Mods\ScumDbApi\
   └── dlls\
       main.dll
   ```

   (If your installation uses the legacy layout `Win64\Mods\`, use that instead.)

3. Edit `ue4ss\Mods\mods.txt` and add **above** the `; Built-in keybinds` line:

   ```
   ScumDbApi : 1
   ```

4. Start the server. On first start the mod creates:

   ```
   Mods\ScumDbApi\config.json     <- your random API key is in here
   Mods\ScumDbApi\logs\           <- mod log + query log
   ```

5. Open `http://127.0.0.1:8210/` — you should see the status dashboard with **ONLINE**.

## Configuration (`config.json`)

```json
{
  "bind_ip": "127.0.0.1",
  "port": "auto",
  "api_keys": {
    "<randomly-generated-on-first-start>": "default"
  },
  "db_path": "auto",
  "max_rows": 10000,
  "log_queries": true,
  "mcp_enabled": true
}
```

| Key | Meaning |
|---|---|
| `bind_ip` | Interface to listen on. `127.0.0.1` = local only (default, safe). `0.0.0.0` = all interfaces (LAN/internet — use a firewall!). |
| `port` | TCP port of the HTTP API |
| `api_keys` | Map of `key: label`. The label appears in the query log. Add as many keys as you like. |
| `db_path` | `"auto"` detects `<server>\SCUM\Saved\SaveFiles\SCUM.db` relative to the server exe. Or set an absolute path. |
| `max_rows` | Maximum rows returned per query (`0` = unlimited) |
| `log_queries` | Log every executed query with its key label |
| `mcp_enabled` | Enable the `/mcp` endpoint |

Changes require a server restart (the mod reads the config once at startup).

## Usage

```bash
# health check (public)
curl http://127.0.0.1:8210/ping

# query (needs key)
curl "http://127.0.0.1:8210/query?sql=SELECT+*+FROM+user_profile+LIMIT+5" ^
     -H "x-api-key: YOUR_KEY"

# tables / schema
curl http://127.0.0.1:8210/tables -H "x-api-key: YOUR_KEY"
curl "http://127.0.0.1:8210/schema?table=user_profile" -H "x-api-key: YOUR_KEY"
```

Full reference with examples: open `http://<bind-ip>:<port>/docs` in a browser.

## MCP client setup

The `/mcp` endpoint implements the MCP **Streamable HTTP** transport (plain JSON
responses, no SSE). Example client configuration:

```json
{
  "mcpServers": {
    "scum-db": {
      "url": "http://127.0.0.1:8210/mcp",
      "headers": { "x-api-key": "YOUR_KEY" }
    }
  }
}
```

Exposed tools: `query_database`, `list_tables`, `describe_table` — plus the
`scumdb://schema` resource with the full database schema as LLM context.

## Building from source

Requirements: CMake + MSVC (Visual Studio 2022, C++ workload).

```bat
cd dll-mod
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --build build --target package --config Release
```

Output: `build\Release\main.dll` — the package target assembles a ready-to-copy
`build\dist\ScumDbApi\` mod folder.

Vendored dependencies in `third_party/`:
[cpp-httplib](https://github.com/yhirose/cpp-httplib) (MIT),
[nlohmann/json](https://github.com/nlohmann/json) (MIT),
[SQLite](https://sqlite.org) (public domain).

### Testing without the game server

`test_loader.exe` loads the DLL exactly like UE4SS does (`LoadLibrary` +
`start_mod`), so all endpoints can be tested locally:

```bat
cd testrun
test_loader.exe main.dll
```

## Security notes

- Plain HTTP — when binding beyond localhost, put it behind a firewall or reverse proxy with TLS.
- The first-start API key is generated with the Windows CSPRNG. Treat `config.json` as a secret.
- Even if the SELECT-only validation were bypassed, the SQLite connection itself is read-only, so the database cannot be modified through this API.

## Credits

Made with ❤️ by **[HellBz](https://contestl.ink/go/hellbz)**, Claude-Code and SWE

- Original Python implementation by **HellBz** with support from Synthia (preserved on the `legacy-python` branch)
- DLL mod implementation: same idea, rebuilt as a self-contained UE4SS mod — in-process, zero dependencies, with MCP support

MIT License
