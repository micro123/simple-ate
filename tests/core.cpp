#include "ate.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <future>
#include <iostream>

using namespace Ate;
using namespace Simple::TestEngine;
using namespace std::chrono_literals;

void require(bool ok, const char *message)
{
    if (!ok)
    {
        throw std::runtime_error(message);
    }
}

int main(int argc, char **argv)
try
{
    if (argc != 2)
    {
        return 2;
    }
    const str which = argv[1];
    auto      dir   = fs::absolute("run-" + Guid {}.to_string());
    Project   p(dir);
    if (which == "project")
    {
        p.sequence = {1000, 300};
        p.bench    = {Scenario::Low, Scenario::Timeout};
        take(p.save_flow());
        take(p.save_bench());
        Project copy(dir);
        require(copy.sequence == p.sequence && copy.bench == p.bench, "project round trip");
        take(publish(dir / "sequence.json",
                     {
                         {"load_mA",      -5 },
                         {"tolerance_mV", 600}
        }));
        bool rejected = false;
        try
        {
            Project invalid(dir);
        }
        catch (const std::runtime_error &)
        {
            rejected = true;
        }
        require(rejected, "invalid current accepted");
        take(p.save_flow());
        take(publish(dir / "bench.json",
                     {
                         {"A", 3},
                         {"B", 0}
        }));
        rejected = false;
        try
        {
            Project invalid(dir);
        }
        catch (const std::runtime_error &)
        {
            rejected = true;
        }
        require(rejected, "invalid station input accepted");
    }
    else
    {
        Path db {(dir / "history.db").native()};
        auto store = take(ResultStore::open(db));
        p.bench.b  = which == "timeout"                      ? Scenario::Timeout
                     : (which == "fail" || which == "limit") ? Scenario::Low
                                                             : Scenario::Normal;
        if (which == "limit")
        {
            p.sequence = {1000, 600};
        }
        StopSource                    stop;
        std::shared_ptr<DebugSession> debug;
        if (which == "debug" || which == "cancel")
        {
            debug = std::make_shared<DebugSession>(std::vector<Breakpoint> {
                {"loaded", Boundary::Before, "A"}
            });
        }
        auto task = std::async(std::launch::async,
                               [&]
                               {
                                   return run(p.sequence, p.bench, store, stop.get_token(), debug);
                               });
        if (debug)
        {
            auto frame = take(debug->wait("A", SteadyClock::now() + 4s));
            require(frame.step == "loaded" && *frame.inputs.at("current").as_signed_integer() == 2000, "wrong frame");
            if (which == "cancel")
            {
                stop.request_stop();
            }
            else
            {
                take(debug->resume(frame.id, Resume::Step));
                auto next = take(debug->wait("A", SteadyClock::now() + 4s));
                require(next.boundary == Boundary::After && next.step == "loaded", "step boundary");
                take(debug->resume(next.id));
            }
        }
        auto batch = take(task.get());
        require(batch.stations.size() == 2, "station count");
        auto &a = batch.stations[0];
        auto &b = batch.stations[1];
        require(a.run != b.run, "run identity");
        for (auto &s : batch.stations)
        {
            require(s.cleanup_verified && s.entries.back().step == "release" &&
                        s.entries.back().kind == EntryKind::Called,
                    "unconfirmed cleanup");
        }
        if (which == "cancel")
        {
            require(a.state == RunState::Cancelled, "stop not confirmed");
        }
        else
        {
            require(a.verdict == Verdict::Pass &&
                        a.entries[3].result.outputs.at("mean") == ConfigNode(which == "limit" ? 11900 : 11800),
                    "normal reading");
            require(b.entries[1].result.outputs.at("mean") == ConfigNode(12000), "idle measurement lost");
            if (which == "timeout")
            {
                require(b.state == RunState::TimedOut && b.entries[3].result.outputs.empty(), "invalid timeout output");
            }
            else
            {
                require(b.verdict == (which == "fail" ? Verdict::Fail : Verdict::Pass), "wrong verdict");
                int expected = which == "limit" ? 11400 : which == "fail" ? 11300 : 11800;
                require(b.entries[3].result.outputs.at("mean") == ConfigNode(expected), "loaded measurement");
            }
        }
        store.reset();
        auto reopened = take(ResultStore::open(db));
        require(take(reopened->history()).size() == 2, "missing journal");
        require(take(reopened->read(a.run)).summary.state == a.state, "persisted state");
        auto report = history(reopened);
        std::cout << report;
        require(report.contains("清理已确认"), "history incomplete");
        if (which == "timeout")
        {
            require(report.contains("完成 1/2    超时"), "partial measurement count");
        }
        if (which == "fail")
        {
            require(report.contains("完成 2/2    不合格"), "failed measurement count");
        }
    }
    fs::remove_all(dir);
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << "\n";
    return 1;
}
