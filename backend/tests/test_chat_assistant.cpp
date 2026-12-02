// UC-7 Interact with AI Chatbot: the assistant answers and acts through the real controllers.

#include <gmock/gmock.h>

#include "common/Time.h"

namespace cramberry {
namespace {


// ---------------------------------------------------------------- LocalClock

TEST(LocalClock, ShowsAUtcDeadlineInTheStudentsLocalTime) {
    const LocalClock central{-360};
    // Sunday 11:59 PM in Dallas is Monday 05:59 UTC (DEF-NK-02 printed the UTC one).
    const Timestamp due = makeTimestamp(2026, 11, 30, 5, 59);
    EXPECT_EQ(central.format(due), "Sun Nov 29, 11:59 PM");
    EXPECT_EQ(central.dateOf(due), (LocalDate{2026, 11, 29}));
    EXPECT_EQ(central.weekdayOf(due), Day::Sun);
    EXPECT_EQ(LocalClock{}.format(due), "Mon Nov 30, 5:59 AM");
}

TEST(LocalClock, TurnsALocalDateAndTimeIntoUtc) {
    const LocalClock central{-360};
    EXPECT_EQ(central.toUtc({2026, 12, 4}, hm(10)), makeTimestamp(2026, 12, 4, 16, 0));
    EXPECT_EQ(central.toUtc({2026, 12, 31}, hm(23, 59)), makeTimestamp(2027, 1, 1, 5, 59));
    const LocalClock tokyo{540};
    EXPECT_EQ(tokyo.toUtc({2026, 12, 1}, hm(8)), makeTimestamp(2026, 11, 30, 23, 0));
    EXPECT_EQ(tokyo.format(makeTimestamp(2026, 11, 30, 23, 0)), "Tue Dec 1, 8:00 AM");
}

TEST(LocalClock, KnowsWhichDatesExist) {
    EXPECT_TRUE((LocalDate{2028, 2, 29}).isValid());
    EXPECT_FALSE((LocalDate{2026, 2, 30}).isValid());
    EXPECT_FALSE((LocalDate{2026, 13, 1}).isValid());
}

}  // namespace
}  // namespace cramberry
