#pragma once

#include <ostream>
#include <string_view>

namespace gojupa::test {

struct ScenarioTrace {
    std::string_view command;
    std::string_view book_before;
    std::string_view book_after;
    std::string_view executions;
    std::string_view private_reports;
    std::string_view public_events;
};

inline void write_scenario_trace(std::ostream& out, const ScenarioTrace& trace)
{
    out << "Command:\n"
        << trace.command << '\n'
        << "Book before:\n"
        << trace.book_before << '\n'
        << "Book after:\n"
        << trace.book_after << '\n'
        << "Ordered executions:\n"
        << trace.executions << '\n'
        << "Private reports:\n"
        << trace.private_reports << '\n'
        << "Public events:\n"
        << trace.public_events << '\n';
}

}  // namespace gojupa::test
