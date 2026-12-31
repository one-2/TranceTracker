// The performance log's sender for the desktop and the handhelds (ui/perf_log.h): one plain HTTP POST
// on a thread of its own. No TLS, so an https:// address is not sent to from these builds.

#ifndef POCKETTRACKER_PERF_HTTP_H
#define POCKETTRACKER_PERF_HTTP_H

#include "ui/perf_log.h"

#include <atomic>
#include <memory>
#include <string>

namespace ptshell {

class HttpPerfSender : public pt::ui::PerfSender {
  public:
    // False on a build that has no sockets here (Windows, the browser).
    static bool available();

    void post(const std::string& url, const std::string& body) override;
    int  result() override { return state_ ? state_->load() : -1; }

  private:
    // Shared with the thread, which may outlive this.
    std::shared_ptr<std::atomic<int>> state_;
};

// The hardware's model name, "" if the system has none. Never the host's name.
std::string device_model();

}  // namespace ptshell

#endif  // POCKETTRACKER_PERF_HTTP_H
