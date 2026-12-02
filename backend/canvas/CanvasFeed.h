#pragma once

// Importing deadlines from a student's Canvas Calendar Feed (Calendar > Calendar Feed in Canvas).
// Everything here is pure: the network fetch is passed in as a FeedFetcher, so the whole
// pipeline runs in tests without Canvas.

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "common/Outcome.h"
#include "common/Time.h"
#include "tasks/Task.h"

namespace cramberry::canvas {

constexpr std::size_t kMaxFeedBytes = 2 * 1024 * 1024;
constexpr double kFetchTimeoutSeconds = 10.0;

// A feed link that passed every rule in parseFeedUrl. The only way to get one.
struct FeedLocation {
    std::string host;  // lower-case, e.g. "utdallas.instructure.com"
    std::string path;  // starts with /feeds/calendars/
    std::string url() const { return "https://" + host + path; }
};

// https (or webcal, which Canvas also shows) only, port 443, no user info, host an
// *.instructure.com subdomain or one of extraHosts (a school's own Canvas domain), path
// /feeds/calendars/<name>. The error messages are written for the student.
Outcome<FeedLocation> parseFeedUrl(std::string_view text, const std::vector<std::string>& extraHosts);

// Where a redirect from `from` may go: a feed path on the same host, nowhere else.
Outcome<FeedLocation> followRedirect(const FeedLocation& from, std::string_view location);

// "a.edu, b.edu" -> {"a.edu", "b.edu"} (the CRAMBERRY_CANVAS_HOSTS format).
std::vector<std::string> parseHostList(std::string_view list);

// False for loopback, private, link-local, carrier-grade NAT, multicast, documentation and
// other non-internet ranges, so a feed host can't point the server at its own network.
bool isPublicIpv4(std::array<std::uint8_t, 4> address);
bool isPublicIpv6(std::array<std::uint8_t, 16> address);

struct CanvasDeadline {
    std::string uid;          // "event-assignment-123"
    std::string title;        // "Homework 5"
    std::string courseLabel;  // "CS-3354-001", from "Homework 5 [CS-3354-001]"; may be empty
    Timestamp dueAt = 0;
    TaskType kind = TaskType::Assignment;  // Assignment or Exam
    std::string url;          // the assignment page in Canvas, https only; may be empty
};

// Deadlines in an .ics feed that are still ahead of now, in due order. Keeps assignments
// (Canvas UIDs event-assignment-*) and events whose title reads like an exam, quiz or other
// deadline. All-day dates are due at 11:59 PM on that date in the student's time zone.
std::vector<CanvasDeadline> parseFeed(std::string_view ics, Timestamp now, int utcOffsetMinutes);

using FeedFetcher = std::function<Outcome<std::string>(const FeedLocation&)>;

struct CanvasPreview {
    std::vector<CanvasDeadline> deadlines;
    int alreadyAdded = 0;  // left out because a deadline with the same title and due time exists
};

// The preview pipeline: check the link, fetch it, parse it and drop what the student already has.
Outcome<CanvasPreview> previewImport(std::string_view feedUrl, const std::vector<std::string>& extraHosts,
                                     const FeedFetcher& fetch, const std::vector<Task>& existing,
                                     Timestamp now, int utcOffsetMinutes);

}  // namespace cramberry::canvas
