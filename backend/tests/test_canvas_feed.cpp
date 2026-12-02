#include <gtest/gtest.h>

#include <fstream>
#include <sstream>

#include "canvas/CanvasFeed.h"

namespace cramberry::canvas {
namespace {

const Timestamp kNow = makeTimestamp(2026, 12, 2, 12, 0);
constexpr int kCentral = -360;
const std::string kFeed = "https://utdallas.instructure.com/feeds/calendars/user_8aGx2kQ9zT3fLm.ics";

std::string fixture() {
    std::ifstream in(CRAMBERRY_TEST_DATA_DIR "/canvas_feed.ics", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

struct Expected {
    std::string uid, title, course, due;
    TaskType kind;
};

TEST(CanvasFeed, ParsesUpcomingDeadlinesFromACanvasFeed) {
    const auto found = parseFeed(fixture(), kNow, kCentral);
    const std::vector<Expected> expected = {
        {"event-assignment-1001", "Homework 5", "CS-3354-001", "2026-12-05 05:59 UTC", TaskType::Assignment},
        {"event-assignment-1002", "Project 2: Final Report, Part A; draft", "CS-3354-001", "2026-12-07 05:59 UTC",
         TaskType::Assignment},
        {"event-assignment-1003", "Quiz 3", "MATH-2418-002", "2026-12-08 16:00 UTC", TaskType::Exam},
        {"event-assignment-1004", "Reading response, ch. 4\\5", "HIST-1301-010", "2026-12-11 05:59 UTC",
         TaskType::Assignment},
        {"event-calendar-event-56", "Midterm Exam", "CS-3354-001", "2026-12-15 15:00 UTC", TaskType::Exam},
        {"event-assignment-1005", "Summer Project Proposal", "CS-4485-001", "2027-06-16 04:59 UTC",
         TaskType::Assignment},
    };
    ASSERT_EQ(found.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(expected[i].uid);
        EXPECT_EQ(found[i].uid, expected[i].uid);
        EXPECT_EQ(found[i].title, expected[i].title);
        EXPECT_EQ(found[i].courseLabel, expected[i].course);
        EXPECT_EQ(formatTimestamp(found[i].dueAt), expected[i].due);
        EXPECT_EQ(found[i].kind, expected[i].kind);
    }
    EXPECT_EQ(found[0].url, "https://utdallas.instructure.com/courses/77/assignments/1001");
}

TEST(CanvasFeed, AllDayDatesAreDueAt1159PmInTheStudentsTimeZone) {
    for (const auto& d : parseFeed(fixture(), kNow, 0)) {
        if (d.uid == "event-assignment-1004") EXPECT_EQ(formatTimestamp(d.dueAt), "2026-12-10 23:59 UTC");
    }
    for (const auto& d : parseFeed(fixture(), kNow, 330)) {
        if (d.uid == "event-assignment-1004") EXPECT_EQ(formatTimestamp(d.dueAt), "2026-12-10 18:29 UTC");
    }
}

TEST(CanvasFeed, TzidWithoutATimezoneBlockUsesTheStudentsOffset) {
    const std::string ics =
        "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:event-assignment-9\nSUMMARY:Lab report [PHYS-2125-001]\n"
        "DTSTART;TZID=America/Denver:20261204T120000\nEND:VEVENT\nEND:VCALENDAR\n";
    const auto found = parseFeed(ics, kNow, -420);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(formatTimestamp(found[0].dueAt), "2026-12-04 19:00 UTC");
}

TEST(CanvasFeed, TitlesWithoutACourseLabelKeepTheWholeSummary) {
    const std::string ics =
        "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:event-assignment-10\nSUMMARY:Essay [draft] due Friday\n"
        "DTSTART:20261204T120000Z\nEND:VEVENT\nEND:VCALENDAR\n";
    const auto found = parseFeed(ics, kNow, 0);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].title, "Essay [draft] due Friday");
    EXPECT_EQ(found[0].courseLabel, "");
}

TEST(CanvasFeedUrl, AcceptsCanvasFeedLinks) {
    const auto plain = parseFeedUrl(kFeed, {});
    ASSERT_TRUE(plain);
    EXPECT_EQ(plain.value().host, "utdallas.instructure.com");
    EXPECT_EQ(plain.value().path, "/feeds/calendars/user_8aGx2kQ9zT3fLm.ics");

    const auto webcal = parseFeedUrl("  webcal://UTDallas.Instructure.com:443/feeds/calendars/user_abc.ics ", {});
    ASSERT_TRUE(webcal);
    EXPECT_EQ(webcal.value().url(), "https://utdallas.instructure.com/feeds/calendars/user_abc.ics");

    const auto school = parseFeedUrl("https://elearning.utdallas.edu/feeds/calendars/user_abc.ics",
                                     parseHostList(" elearning.utdallas.edu , canvas.example.edu"));
    ASSERT_TRUE(school);
    EXPECT_EQ(school.value().host, "elearning.utdallas.edu");
}

TEST(CanvasFeedUrl, RefusesLinksThatAreNotCanvasFeeds) {
    const std::vector<std::string> refused = {
        "",
        "http://utdallas.instructure.com/feeds/calendars/user_abc.ics",
        "ftp://utdallas.instructure.com/feeds/calendars/user_abc.ics",
        "https://example.com/feeds/calendars/user_abc.ics",
        "https://instructure.com/feeds/calendars/user_abc.ics",
        "https://evilinstructure.com/feeds/calendars/user_abc.ics",
        "https://utdallas.instructure.com.evil.com/feeds/calendars/user_abc.ics",
        "https://evil.com#.instructure.com/feeds/calendars/user_abc.ics",
        "https://evil.com@utdallas.instructure.com/feeds/calendars/user_abc.ics",
        "https://utdallas.instructure.com:8443/feeds/calendars/user_abc.ics",
        "https://utdallas.instructure.com/courses/77/assignments",
        "https://utdallas.instructure.com/feeds/calendars/",
        "https://utdallas.instructure.com/feeds/calendars/../../api/v1/users/self",
        "https://utdallas.instructure.com/feeds/calendars/user_abc.ics?redirect=http://10.0.0.1",
        "https://localhost/feeds/calendars/user_abc.ics",
        "https://127.0.0.1/feeds/calendars/user_abc.ics",
        "https://169.254.169.254/feeds/calendars/user_abc.ics",
        "https://[::1]/feeds/calendars/user_abc.ics",
    };
    for (const auto& url : refused) {
        const auto result = parseFeedUrl(url, {"elearning.utdallas.edu"});
        EXPECT_FALSE(result) << url;
        if (!result) EXPECT_EQ(result.error().code, ErrorCode::InvalidInput) << url;
    }
}

TEST(CanvasFeedUrl, RedirectsMayOnlyStayOnTheSameCanvasHost) {
    const FeedLocation from{"utdallas.instructure.com", "/feeds/calendars/user_abc.ics"};
    const auto relative = followRedirect(from, "/feeds/calendars/user_abc2.ics");
    ASSERT_TRUE(relative);
    EXPECT_EQ(relative.value().url(), "https://utdallas.instructure.com/feeds/calendars/user_abc2.ics");
    EXPECT_FALSE(followRedirect(from, "https://other.instructure.com/feeds/calendars/user_abc.ics"));
    EXPECT_FALSE(followRedirect(from, "https://169.254.169.254/latest/meta-data/"));
    EXPECT_FALSE(followRedirect(from, "http://utdallas.instructure.com/feeds/calendars/user_abc.ics"));
    EXPECT_FALSE(followRedirect(from, "/login"));
}

TEST(CanvasFeedAddresses, OnlyPublicInternetAddressesAreFetched) {
    using V4 = std::array<std::uint8_t, 4>;
    for (const V4 a : {V4{127, 0, 0, 1}, V4{10, 1, 2, 3}, V4{172, 16, 0, 1}, V4{172, 31, 255, 255},
                       V4{192, 168, 1, 1}, V4{169, 254, 169, 254}, V4{100, 64, 0, 1}, V4{0, 0, 0, 0},
                       V4{224, 0, 0, 1}, V4{255, 255, 255, 255}, V4{198, 18, 0, 1}}) {
        EXPECT_FALSE(isPublicIpv4(a)) << int(a[0]) << "." << int(a[1]) << "." << int(a[2]) << "." << int(a[3]);
    }
    for (const V4 a : {V4{8, 8, 8, 8}, V4{151, 101, 1, 1}, V4{172, 32, 0, 1}, V4{52, 1, 2, 3}}) {
        EXPECT_TRUE(isPublicIpv4(a)) << int(a[0]) << "." << int(a[1]) << "." << int(a[2]) << "." << int(a[3]);
    }

    using V6 = std::array<std::uint8_t, 16>;
    const V6 loopback{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const V6 linkLocal{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const V6 uniqueLocal{0xfd, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const V6 mappedLoopback{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 127, 0, 0, 1};
    const V6 nat64Metadata{0, 0x64, 0xff, 0x9b, 0, 0, 0, 0, 0, 0, 0, 0, 169, 254, 169, 254};
    const V6 mappedPublic{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 8, 8, 8, 8};
    const V6 cloudflare{0x26, 0x06, 0x47, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x11, 0x11};
    for (const auto& a : {loopback, linkLocal, uniqueLocal, mappedLoopback, nat64Metadata}) EXPECT_FALSE(isPublicIpv6(a));
    EXPECT_TRUE(isPublicIpv6(mappedPublic));
    EXPECT_TRUE(isPublicIpv6(cloudflare));
}

TEST(CanvasImportPreview, FetchesTheFeedAndLeavesOutDeadlinesTheStudentAlreadyHas) {
    std::vector<std::string> fetched;
    const FeedFetcher fetch = [&](const FeedLocation& at) -> Outcome<std::string> {
        fetched.push_back(at.url());
        return fixture();
    };
    Task homework5;
    homework5.title = "homework 5 ";
    homework5.dueAt = makeTimestamp(2026, 12, 5, 5, 59);
    Task sameTitleOtherDay;
    sameTitleOtherDay.title = "Quiz 3";
    sameTitleOtherDay.dueAt = makeTimestamp(2026, 12, 9, 16, 0);

    const auto preview = previewImport(kFeed, {}, fetch, {homework5, sameTitleOtherDay}, kNow, kCentral);
    ASSERT_TRUE(preview);
    EXPECT_EQ(fetched, std::vector<std::string>{kFeed});
    EXPECT_EQ(preview.value().alreadyAdded, 1);
    ASSERT_EQ(preview.value().deadlines.size(), 5u);
    EXPECT_EQ(preview.value().deadlines[0].title, "Project 2: Final Report, Part A; draft");
    EXPECT_EQ(preview.value().deadlines[1].title, "Quiz 3");
}

TEST(CanvasImportPreview, RefusedLinksAreNeverFetched) {
    int calls = 0;
    const FeedFetcher fetch = [&](const FeedLocation&) -> Outcome<std::string> {
        ++calls;
        return fixture();
    };
    const auto result =
        previewImport("https://169.254.169.254/feeds/calendars/user_abc.ics", {}, fetch, {}, kNow, kCentral);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::InvalidInput);
    EXPECT_EQ(calls, 0);
}

TEST(CanvasImportPreview, RefusesResponsesThatAreNotACalendarOrAreTooBig) {
    const auto answer = [](std::string body) {
        return FeedFetcher([body](const FeedLocation&) -> Outcome<std::string> { return body; });
    };
    const auto html = previewImport(kFeed, {}, answer("<html>Log in to Canvas</html>"), {}, kNow, kCentral);
    ASSERT_FALSE(html);
    EXPECT_EQ(html.error().code, ErrorCode::Unprocessable);

    const auto huge = previewImport(kFeed, {}, answer("BEGIN:VCALENDAR\n" + std::string(kMaxFeedBytes, 'x')), {},
                                    kNow, kCentral);
    ASSERT_FALSE(huge);
    EXPECT_EQ(huge.error().code, ErrorCode::Unprocessable);

    const FeedFetcher down = [](const FeedLocation&) -> Outcome<std::string> {
        return Error{ErrorCode::Unavailable, "Canvas took too long to answer.", {}};
    };
    const auto failed = previewImport(kFeed, {}, down, {}, kNow, kCentral);
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code, ErrorCode::Unavailable);
}

}  // namespace
}  // namespace cramberry::canvas
