#pragma once

namespace scumapi::http {

// Blocking call - run this in its own thread. Returns when the server stops
// or fails to bind.
void run_server();

// Signals the server to shut down (best effort, used at unload).
void stop_server();

} // namespace scumapi::http
