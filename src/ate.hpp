#pragma once
#include <libsimple/extras/test_results.hpp>
#include <filesystem>
#include <nlohmann/json.hpp>

namespace Ate
{
    using namespace Simple;
    namespace Engine = Simple::TestEngine;
    namespace fs     = std::filesystem;
    using Json       = nlohmann::json;

    template <class T>
    T take(Result<T> r)
    {
        if (!r)
        {
            throw std::runtime_error(r.error().describe());
        }
        return std::move(*r);
    }

    inline void take(Status r)
    {
        if (!r)
        {
            throw std::runtime_error(r.error().describe());
        }
    }

    // The stored integers are mA and mV. Each station selects a simulated input set.
    struct Sequence
    {
        int  load                               = 2000;
        int  tolerance                          = 600;
        bool operator==(const Sequence &) const = default;
    };
    enum class Scenario
    {
        Normal,
        Low,
        Timeout
    };

    struct Bench
    {
        Scenario a = Scenario::Normal, b = Scenario::Low;
        bool     operator==(const Bench &) const = default;
    };

    Status publish(const fs::path &, const Json &);
    Json   read_json(const fs::path &);

    struct Project
    {
        fs::path root;
        Sequence sequence, saved_sequence;
        Bench    bench, saved_bench;
        explicit Project(fs::path folder);
        Status save_flow();
        Status save_bench();
    };

    using Store = std::shared_ptr<Engine::ResultStore>;
    Result<Engine::BatchResult> run(Sequence, Bench, Store, StopToken stop = {},
                                    std::shared_ptr<Engine::DebugSession> debug = {});
    str                         history(const Store &);
} // namespace Ate
