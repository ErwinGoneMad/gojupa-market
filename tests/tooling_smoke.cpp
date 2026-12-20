#include "support/scenario_trace.hpp"

#include <iostream>
#include <sstream>
#include <string_view>

int main()
{
    const gojupa::test::ScenarioTrace trace{
        .command = "command sample",
        .book_before = "before sample",
        .book_after = "after sample",
        .executions = "execution sample",
        .private_reports = "private sample",
        .public_events = "public sample",
    };
    constexpr std::string_view expected =
        "Command:\ncommand sample\n"
        "Book before:\nbefore sample\n"
        "Book after:\nafter sample\n"
        "Ordered executions:\nexecution sample\n"
        "Private reports:\nprivate sample\n"
        "Public events:\npublic sample\n";

    std::ostringstream out;
    gojupa::test::write_scenario_trace(out, trace);
    if (out.view() != expected) {
        std::cerr << "Unexpected scenario diagnostic:\n" << out.view();
        return 1;
    }
    return 0;
}
