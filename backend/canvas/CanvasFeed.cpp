#include "canvas/CanvasFeed.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <optional>
#include <regex>
#include <set>

namespace cramberry::canvas {

namespace {

const char* const kNotAFeedLink =
    "That isn't a Canvas calendar feed link. In Canvas, open Calendar, choose Calendar Feed and copy the link "
    "it shows.";

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return std::tolower(c); });
    return out;
}

std::string_view trim(std::string_view text) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return text;
}

bool startsWithNoCase(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && lower(text.substr(0, prefix.size())) == prefix;
}

bool isHostName(std::string_view host) {
    if (host.empty() || host.size() > 253 || host.front() == '.' || host.back() == '.' ||
        host.find("..") != std::string_view::npos) {
        return false;
    }
    return std::all_of(host.begin(), host.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
    });
}

bool isFeedPath(std::string_view path) {
    constexpr std::string_view prefix = "/feeds/calendars/";
    if (path.substr(0, prefix.size()) != prefix) return false;
    const auto name = path.substr(prefix.size());
    if (name.empty() || name.size() > 512 || name.find("..") != std::string_view::npos) return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.';
    });
}

// ---- iCalendar (RFC 5545) ----

struct Property {
    std::string name;
    std::map<std::string, std::string> params;
    std::string value;
};

// Joins folded lines (a line starting with a space or tab continues the one before it).
std::vector<std::string> unfold(std::string_view ics) {
    if (ics.substr(0, 3) == "\xEF\xBB\xBF") ics.remove_prefix(3);
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= ics.size()) {
        auto end = ics.find('\n', start);
        if (end == std::string_view::npos) end = ics.size();
        auto line = ics.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty() && (line.front() == ' ' || line.front() == '\t') && !lines.empty()) {
            lines.back().append(line.substr(1));
        } else if (!line.empty()) {
            lines.emplace_back(line);
        }
        start = end + 1;
    }
    return lines;
}

std::optional<Property> parseLine(const std::string& line) {
    bool quoted = false;
    std::size_t colon = std::string::npos;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') quoted = !quoted;
        if (line[i] == ':' && !quoted) {
            colon = i;
            break;
        }
    }
    if (colon == std::string::npos) return std::nullopt;
    Property p;
    p.value = line.substr(colon + 1);
    const std::string head = line.substr(0, colon);
    std::size_t pos = head.find(';');
    p.name = lower(head.substr(0, pos));
    while (pos != std::string::npos) {
        const auto next = head.find(';', pos + 1);
        const auto param = head.substr(pos + 1, next == std::string::npos ? std::string::npos : next - pos - 1);
        const auto eq = param.find('=');
        if (eq != std::string::npos) {
            std::string value = param.substr(eq + 1);
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
            p.params[lower(param.substr(0, eq))] = value;
        }
        pos = next;
    }
    return p;
}

// TEXT values escape \n, \, \; and \\.
std::string unescapeText(std::string_view value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[++i];
            out += (next == 'n' || next == 'N') ? ' ' : next;
        } else {
            out += value[i];
        }
    }
    return out;
}

// Wall-clock minutes since the epoch as if the wall clock were UTC.
struct WallTime {
    LocalDate date;
    int minute = 0;
    bool utc = false;
    bool allDay = false;
    Timestamp asUtc() const { return makeTimestamp(date.year, date.month, date.day, 0, 0) + minute; }
};

int digits(std::string_view text, std::size_t at, std::size_t count) {
    int n = 0;
    for (std::size_t i = at; i < at + count; ++i) {
        if (i >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i]))) return -1;
        n = n * 10 + (text[i] - '0');
    }
    return n;
}

std::optional<WallTime> parseDateTime(std::string_view value) {
    WallTime t;
    const int y = digits(value, 0, 4), mo = digits(value, 4, 2), d = digits(value, 6, 2);
    if (y < 0 || mo < 0 || d < 0) return std::nullopt;
    t.date = {y, static_cast<unsigned>(mo), static_cast<unsigned>(d)};
    if (!t.date.isValid()) return std::nullopt;
    if (value.size() == 8) {
        t.allDay = true;
        return t;
    }
    if (value.size() < 15 || value[8] != 'T') return std::nullopt;
    const int h = digits(value, 9, 2), mi = digits(value, 11, 2);
    if (h < 0 || h > 23 || mi < 0 || mi > 59) return std::nullopt;
    t.minute = hm(h, mi);
    t.utc = value.size() > 15 && value[15] == 'Z';
    return t;
}

// "-0500" / "+0530" / "-050000" -> minutes east of UTC.
std::optional<int> parseOffset(std::string_view value) {
    if (value.size() < 5 || (value[0] != '+' && value[0] != '-')) return std::nullopt;
    const int h = digits(value, 1, 2), m = digits(value, 3, 2);
    if (h < 0 || m < 0) return std::nullopt;
    return (value[0] == '-' ? -1 : 1) * hm(h, m);
}

// One STANDARD or DAYLIGHT block of a VTIMEZONE.
struct Observance {
    WallTime start;
    int offsetTo = 0;
    unsigned byMonth = 0;  // from RRULE:FREQ=YEARLY;BYMONTH=..;BYDAY=..; 0 when there is no rule
    int nth = 0;           // 2 for 2SU, -1 for -1SU
    unsigned weekday = 0;  // 0 = Sunday, as std::chrono::weekday counts

    // When this observance last began at or before `local` (wall-clock minutes), if ever.
    std::optional<Timestamp> lastOnset(Timestamp local) const {
        const Timestamp first = start.asUtc();
        if (local < first) return std::nullopt;
        if (!byMonth || !nth) return first;
        using namespace std::chrono;
        const int year = static_cast<int>(year_month_day{floor<days>(sys_time<minutes>{minutes{local}})}.year());
        for (int y : {year, year - 1}) {
            const auto ym = std::chrono::year{y} / month{byMonth};
            const sys_days day = nth > 0 ? sys_days{ym / weekday_indexed{std::chrono::weekday{this->weekday}, static_cast<unsigned>(nth)}}
                                         : sys_days{ym / weekday_last{std::chrono::weekday{this->weekday}}};
            const Timestamp onset = duration_cast<minutes>(day.time_since_epoch()).count() + start.minute;
            if (onset <= local && onset >= first) return onset;
        }
        return first;
    }
};

void readRule(std::string_view rule, Observance& o) {
    static const std::vector<std::string> days = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
    std::string text(rule);
    if (text.find("FREQ=YEARLY") == std::string::npos) return;
    std::smatch m;
    if (std::regex_search(text, m, std::regex("BYMONTH=(\\d{1,2})"))) o.byMonth = static_cast<unsigned>(std::stoi(m[1]));
    if (std::regex_search(text, m, std::regex("BYDAY=([+-]?\\d)(SU|MO|TU|WE|TH|FR|SA)"))) {
        o.nth = std::stoi(m[1]);
        o.weekday = static_cast<unsigned>(std::find(days.begin(), days.end(), m[2].str()) - days.begin());
    }
}

using Zones = std::map<std::string, std::vector<Observance>>;

Timestamp toUtc(const WallTime& t, const std::string& tzid, const Zones& zones, int studentOffset) {
    if (t.allDay) return LocalClock{studentOffset}.toUtc(t.date, hm(23, 59));
    if (t.utc) return t.asUtc();
    int offset = studentOffset;
    if (const auto zone = zones.find(tzid); zone != zones.end()) {
        std::optional<Timestamp> latest;
        for (const auto& o : zone->second) {
            const auto onset = o.lastOnset(t.asUtc());
            if (onset && (!latest || *onset > *latest)) {
                latest = onset;
                offset = o.offsetTo;
            }
        }
    }
    return t.asUtc() - offset;
}

// The same words the syllabus importer's guessType (frontend create/syllabus.ts) looks for.
bool readsLikeExam(const std::string& title) {
    static const std::regex exam("\\b(exams?|midterms?|quiz(zes)?|tests?)\\b", std::regex::icase);
    static const std::regex final("\\bfinals?\\b", std::regex::icase);
    static const std::regex work("\\b(projects?|reports?|papers?|essays?|presentations?|assignments?|homework)\\b",
                                 std::regex::icase);
    return std::regex_search(title, exam) || (std::regex_search(title, final) && !std::regex_search(title, work));
}

bool readsLikeDeadline(const std::string& title) {
    static const std::regex deadline(
        "\\b(due|deadline|submit|submission|assignments?|homework|hw\\s*\\d*|projects?|papers?|essays?|reports?)\\b",
        std::regex::icase);
    return std::regex_search(title, deadline);
}

// "Homework 5 [CS-3354-001]" -> {"Homework 5", "CS-3354-001"}
std::pair<std::string, std::string> splitCourse(std::string summary) {
    std::string label;
    const auto trimmed = std::string(trim(summary));
    if (!trimmed.empty() && trimmed.back() == ']') {
        const auto open = trimmed.rfind('[');
        if (open != std::string::npos && open > 0) {
            label = std::string(trim(std::string_view(trimmed).substr(open + 1, trimmed.size() - open - 2)));
            summary = trimmed.substr(0, open);
        }
    }
    std::string title(trim(summary));
    if (title.size() > 200) {
        std::size_t cut = 200;
        while (cut > 0 && (static_cast<unsigned char>(title[cut]) & 0xC0) == 0x80) --cut;
        title = std::string(trim(std::string_view(title).substr(0, cut)));
    }
    return {title.empty() ? "Canvas deadline" : title, label};
}

using Fields = std::map<std::string, Property>;

std::optional<CanvasDeadline> toDeadline(const Fields& f, const Zones& zones, Timestamp now, int offset) {
    auto field = [&](const char* name) -> const Property* {
        const auto it = f.find(name);
        return it == f.end() ? nullptr : &it->second;
    };
    const Property* when = field("due");
    if (!when) when = field("dtstart");
    if (!when) return std::nullopt;
    const auto wall = parseDateTime(when->value);
    if (!wall) return std::nullopt;
    const std::string tzid = when->params.count("tzid") ? when->params.at("tzid") : "";

    CanvasDeadline d;
    d.uid = field("uid") ? field("uid")->value : "";
    std::tie(d.title, d.courseLabel) = splitCourse(field("summary") ? unescapeText(field("summary")->value) : "");
    const bool assignment = d.uid.rfind("event-assignment-", 0) == 0;
    const bool exam = readsLikeExam(d.title);
    if (!assignment && !exam && !readsLikeDeadline(d.title)) return std::nullopt;
    d.kind = exam ? TaskType::Exam : TaskType::Assignment;
    d.dueAt = toUtc(*wall, tzid, zones, offset);
    if (d.dueAt <= now) return std::nullopt;
    if (const auto* url = field("url"); url && url->value.rfind("https://", 0) == 0) d.url = url->value;
    return d;
}

std::string titleKey(std::string_view title) { return lower(trim(title)); }

}  // namespace

Outcome<FeedLocation> parseFeedUrl(std::string_view text, const std::vector<std::string>& extraHosts) {
    text = trim(text);
    if (text.empty()) return invalid("Paste your Canvas calendar feed link.");
    if (text.size() > 2048) return invalid(kNotAFeedLink);
    std::string_view rest;
    if (startsWithNoCase(text, "https://")) {
        rest = text.substr(8);
    } else if (startsWithNoCase(text, "webcal://")) {
        rest = text.substr(9);  // Canvas offers the same feed as webcal://; it is served over https
    } else if (startsWithNoCase(text, "http://")) {
        return invalid("The feed link must start with https://. Copy it again from Canvas.");
    } else {
        return invalid(kNotAFeedLink);
    }
    const auto authorityEnd = rest.find_first_of("/?#");
    std::string_view authority = rest.substr(0, authorityEnd);
    const std::string_view path = authorityEnd == std::string_view::npos ? "" : rest.substr(authorityEnd);
    if (authority.find('@') != std::string_view::npos) {
        return invalid("Feed links can't contain a user name or password.");
    }
    if (const auto colon = authority.find(':'); colon != std::string_view::npos) {
        if (authority.substr(colon + 1) != "443") return invalid("Feed links must use the standard https port.");
        authority = authority.substr(0, colon);
    }
    const std::string host = lower(authority);
    const bool canvasHost = isHostName(host) && host.size() > 16 &&
                            host.compare(host.size() - 16, 16, ".instructure.com") == 0;
    const bool schoolHost = std::any_of(extraHosts.begin(), extraHosts.end(),
                                        [&](const std::string& h) { return lower(h) == host; });
    if (!(canvasHost || (schoolHost && isHostName(host)))) {
        return invalid("Cramberry only imports from Canvas. The link must be on an instructure.com address "
                       "or your school's Canvas site.");
    }
    if (!isFeedPath(path)) return invalid(kNotAFeedLink);
    return FeedLocation{host, std::string(path)};
}

Outcome<FeedLocation> followRedirect(const FeedLocation& from, std::string_view location) {
    location = trim(location);
    const std::string absolute =
        !location.empty() && location.front() == '/' ? "https://" + from.host + std::string(location) : std::string(location);
    const auto next = parseFeedUrl(absolute, {from.host});
    if (!next || next.value().host != from.host) {
        return Error{ErrorCode::Unprocessable,
                     "Canvas sent the feed to a different address, so Cramberry stopped. Copy the link again from "
                     "Calendar Feed in Canvas.",
                     {}};
    }
    return next;
}

std::vector<std::string> parseHostList(std::string_view list) {
    std::vector<std::string> hosts;
    std::size_t start = 0;
    while (start <= list.size()) {
        auto end = list.find(',', start);
        if (end == std::string_view::npos) end = list.size();
        if (const auto host = lower(trim(list.substr(start, end - start))); !host.empty()) hosts.push_back(host);
        start = end + 1;
    }
    return hosts;
}

bool isPublicIpv4(std::array<std::uint8_t, 4> a) {
    const auto in = [&](std::uint8_t b0, std::uint8_t b1, int prefix) {
        const std::uint32_t ip = (std::uint32_t{a[0]} << 24) | (std::uint32_t{a[1]} << 16) |
                                 (std::uint32_t{a[2]} << 8) | a[3];
        const std::uint32_t net = (static_cast<std::uint32_t>(b0) << 24) | (static_cast<std::uint32_t>(b1) << 16);
        const std::uint32_t mask = prefix == 0 ? 0 : ~std::uint32_t{0} << (32 - prefix);
        return (ip & mask) == (net & mask);
    };
    const auto in24 = [&](std::uint8_t b0, std::uint8_t b1, std::uint8_t b2) {
        return a[0] == b0 && a[1] == b1 && a[2] == b2;
    };
    return !(in(0, 0, 8) || in(10, 0, 8) || in(100, 64, 10) || in(127, 0, 8) || in(169, 254, 16) ||
             in(172, 16, 12) || in(192, 168, 16) || in(198, 18, 15) || in24(192, 0, 0) || in24(192, 0, 2) ||
             in24(192, 88, 99) || in24(198, 51, 100) || in24(203, 0, 113) || a[0] >= 224);
}

bool isPublicIpv6(std::array<std::uint8_t, 16> a) {
    const auto zeros = [&](int from, int to) {
        return std::all_of(a.begin() + from, a.begin() + to, [](std::uint8_t b) { return b == 0; });
    };
    const auto v4At = [&](int at) { return std::array<std::uint8_t, 4>{a[at], a[at + 1], a[at + 2], a[at + 3]}; };
    if (zeros(0, 10) && a[10] == 0xff && a[11] == 0xff) return isPublicIpv4(v4At(12));  // ::ffff:a.b.c.d
    if (zeros(0, 12)) return false;                                                  // ::, ::1, ::a.b.c.d
    if (a[0] == 0x00 && a[1] == 0x64 && a[2] == 0xff && a[3] == 0x9b && zeros(4, 12)) {
        return isPublicIpv4(v4At(12));  // NAT64 64:ff9b::/96
    }
    if (a[0] == 0x20 && a[1] == 0x02) return isPublicIpv4(v4At(2));  // 6to4 2002::/16
    if (a[0] == 0x20 && a[1] == 0x01 && a[2] == 0x0d && a[3] == 0xb8) return false;  // documentation
    if (a[0] == 0x20 && a[1] == 0x01 && a[2] == 0x00 && a[3] == 0x00) return false;  // Teredo
    return (a[0] & 0xe0) == 0x20;  // global unicast 2000::/3; rules out fc00::/7, fe80::/10, ff00::/8
}

std::vector<CanvasDeadline> parseFeed(std::string_view ics, Timestamp now, int utcOffsetMinutes) {
    Zones zones;
    std::vector<Fields> items;
    std::vector<std::string> stack;
    Fields current;
    std::string zoneId;
    Observance observance;

    for (const auto& line : unfold(ics)) {
        const auto p = parseLine(line);
        if (!p) continue;
        const std::string value = lower(p->value);
        if (p->name == "begin") {
            stack.push_back(value);
            if (value == "vevent" || value == "vtodo") current.clear();
            if (value == "standard" || value == "daylight") observance = {};
            continue;
        }
        if (p->name == "end") {
            if (!stack.empty()) stack.pop_back();
            if (value == "vevent" || value == "vtodo") items.push_back(std::move(current));
            if ((value == "standard" || value == "daylight") && !zoneId.empty()) zones[zoneId].push_back(observance);
            continue;
        }
        if (stack.empty()) continue;
        const std::string& in = stack.back();
        if (in == "vevent" || in == "vtodo") {
            current.emplace(p->name, *p);  // keeps the first of a repeated property
        } else if (in == "vtimezone" && p->name == "tzid") {
            zoneId = p->value;
        } else if (in == "standard" || in == "daylight") {
            if (p->name == "dtstart") {
                if (const auto t = parseDateTime(p->value)) observance.start = *t;
            } else if (p->name == "tzoffsetto") {
                if (const auto o = parseOffset(p->value)) observance.offsetTo = *o;
            } else if (p->name == "rrule") {
                readRule(p->value, observance);
            }
        }
    }

    std::vector<CanvasDeadline> deadlines;
    std::set<std::string> seen;
    for (const auto& item : items) {
        auto d = toDeadline(item, zones, now, utcOffsetMinutes);
        if (!d || (!d->uid.empty() && !seen.insert(d->uid).second)) continue;
        deadlines.push_back(std::move(*d));
    }
    std::stable_sort(deadlines.begin(), deadlines.end(),
                     [](const CanvasDeadline& a, const CanvasDeadline& b) { return a.dueAt < b.dueAt; });
    return deadlines;
}

Outcome<CanvasPreview> previewImport(std::string_view feedUrl, const std::vector<std::string>& extraHosts,
                                     const FeedFetcher& fetch, const std::vector<Task>& existing,
                                     Timestamp now, int utcOffsetMinutes) {
    const auto location = parseFeedUrl(feedUrl, extraHosts);
    if (!location) return location.error();
    const auto body = fetch(location.value());
    if (!body) return body.error();
    if (body.value().size() > kMaxFeedBytes) {
        return Error{ErrorCode::Unprocessable, "That calendar feed is over 2 MB, which is too big to import.", {}};
    }
    if (body.value().find("BEGIN:VCALENDAR") == std::string::npos) {
        return Error{ErrorCode::Unprocessable,
                     "That link didn't return a calendar. Copy it again from Calendar Feed in Canvas.", {}};
    }
    std::set<std::pair<std::string, Timestamp>> have;
    for (const auto& t : existing) have.emplace(titleKey(t.title), t.dueAt);
    CanvasPreview preview;
    for (auto& d : parseFeed(body.value(), now, utcOffsetMinutes)) {
        if (have.count({titleKey(d.title), d.dueAt})) {
            ++preview.alreadyAdded;
        } else {
            preview.deadlines.push_back(std::move(d));
        }
    }
    return preview;
}

}  // namespace cramberry::canvas
