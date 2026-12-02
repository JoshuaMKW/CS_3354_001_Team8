#pragma once

#include <trantor/net/EventLoopThread.h>

#include <string>

#include "canvas/CanvasFeed.h"

namespace cramberry::canvas {

// Downloads a Canvas calendar feed over https. Refuses hosts that resolve to a private,
// loopback or link-local address, follows redirects only on the same host, gives up after
// kFetchTimeoutSeconds and refuses bodies over kMaxFeedBytes. Never logs the link: it works
// like a password for the student's calendar.
class CanvasFeedClient {
public:
    CanvasFeedClient();
    Outcome<std::string> fetch(const FeedLocation& location);

private:
    trantor::EventLoopThread loopThread_;  // the HTTP client's own loop, so the sync call can't deadlock
};

}  // namespace cramberry::canvas
