#pragma once

#include <string>

namespace scumapi::pages {

// HTML status dashboard for GET / (online status, uptime, db state).
std::string status_page();

// HTML documentation page for GET /docs.
std::string docs_page();

} // namespace scumapi::pages
