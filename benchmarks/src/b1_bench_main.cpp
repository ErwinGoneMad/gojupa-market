#include "b1_runner.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

[[nodiscard]] bool parse_value(std::string_view arg, std::string_view prefix, std::string& out)
{
    if (!arg.starts_with(prefix)) {
        return false;
    }
    out = std::string(arg.substr(prefix.size()));
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
    gojupa::b1::RunnerConfig cfg;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        std::string val;
        if (parse_value(arg, "--mode=", val)) {
            cfg.mode = val;
        } else if (parse_value(arg, "--seed=", val)) {
            cfg.seed = std::strtoull(val.c_str(), nullptr, 10);
        } else if (parse_value(arg, "--samples=", val)) {
            cfg.samples = static_cast<std::size_t>(std::strtoull(val.c_str(), nullptr, 10));
        } else if (parse_value(arg, "--sweep-samples=", val)) {
            cfg.sweep_samples = static_cast<std::size_t>(std::strtoull(val.c_str(), nullptr, 10));
        } else if (parse_value(arg, "--batch-samples=", val)) {
            cfg.batch_samples = static_cast<std::size_t>(std::strtoull(val.c_str(), nullptr, 10));
        } else if (parse_value(arg, "--warmup=", val)) {
            cfg.warmup = static_cast<std::size_t>(std::strtoull(val.c_str(), nullptr, 10));
        } else if (parse_value(arg, "--sustained-seconds=", val)) {
            cfg.sustained_seconds = std::strtod(val.c_str(), nullptr);
        } else if (parse_value(arg, "--sustained-batches=", val)) {
            cfg.sustained_batches =
                static_cast<std::size_t>(std::strtoull(val.c_str(), nullptr, 10));
        } else if (parse_value(arg, "--run-id=", val)) {
            cfg.run_id = val;
        } else if (parse_value(arg, "--run-index=", val)) {
            cfg.run_index = static_cast<std::size_t>(std::strtoull(val.c_str(), nullptr, 10));
        } else if (parse_value(arg, "--out-dir=", val)) {
            cfg.out_dir = val;
        } else if (parse_value(arg, "--cell-filter=", val)) {
            cfg.cell_filter = val;
        } else if (arg == "--companion-batches") {
            cfg.companion_batches = true;
        } else if (arg == "--no-companion-batches") {
            cfg.companion_batches = false;
        } else {
            std::cerr << "Unknown argument: " << arg << '\n';
            return 2;
        }
    }

    if (cfg.mode == "validate") {
        return gojupa::b1::run_validate(cfg);
    }
    if (cfg.mode == "timed") {
        return gojupa::b1::run_timed(cfg);
    }
    std::cerr << "Unsupported --mode=" << cfg.mode << " (expected validate|timed)\n";
    return 2;
}
