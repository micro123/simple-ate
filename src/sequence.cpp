#include "ate.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <array>
#include <format>

namespace Ate
{
    using namespace Engine;
    using Node = ConfigNode;
    using namespace std::chrono_literals;

    Result<BatchResult> run(Sequence flow, Bench rack, Store store, StopToken stop, std::shared_ptr<DebugSession> debug)
    {
        const Engine::Field current {Node::Type::SignedInteger, "mA"}, voltage {Node::Type::SignedInteger, "mV"};
        const Engine::Field mode {.type = Node::Type::SignedInteger, .minimum = Node(0), .maximum = Node(2)};
        auto                env = Environment::create({Resource {.key = "virtualMeter"}});
        if (!env)
        {
            return std::unexpected(env.error());
        }
        // An exclusive logical meter is borrowed for each three-reading transaction.
        StepType load {.id      = "load",
                       .inputs  = {{"current", current}},
                       .outputs = {{"settled", current}},
                       .run     = [](const Context &c)
                       {
                           return Observation {.outputs = {{"settled", c.inputs.at("current")}},
                                               .note    = "模拟负载已稳定"};
                       }};
        StepType sample {
            .id      = "measure",
            .inputs  = {{"current", current}, {"mode", mode}, {"tolerance", voltage}},
            .outputs = {{"mean", voltage}},
            .roles   = {{"meter"}},
            .run     = [](const Context &c)
            {
                auto ma       = *c.inputs.at("current").as_signed_integer();
                auto scenario = static_cast<Scenario>(*c.inputs.at("mode").as_signed_integer());
                auto limit    = *c.inputs.at("tolerance").as_signed_integer();
                s64  sum      = 0;
                for (int i = 0; i < 3; ++i)
                {
                    if (ma && scenario == Scenario::Timeout && i == 1)
                    {
                        return Observation {
                            .error = Error {ErrorKind::TimedOut, "ate.sim", 0, "带载第 2 次读取超时"}};
                    }
                    sum += 12000 - ma / 10 + (i - 1) * 10 - (ma && scenario == Scenario::Low ? 500 : 0);
                }
                auto mean = sum / 3;
                return Observation {.verdict = std::abs(mean - 12000) <= limit ? Verdict::Pass : Verdict::Fail,
                                    .outputs = {{"mean", Node(mean)}},
                                    .note    = std::format("{:.2f} V", mean / 1000.)};
                        }
        };
        StepType cleanup {.id  = "cleanup",
                          .run = [](const Context &)
                          {
                              return Observation {.note = "模拟输出关闭"};
                          }};
        Plan     plan {
            .id             = "dc-dc",
            .parameters     = {{"load", current}, {"tolerance", voltage}},
            .station_inputs = {{"mode", mode}}
        };
        for (const auto &id : {str("idle"), str("loaded")})
        {
            auto set = id + "Load";
            Step configure {.id     = set,
                            .type   = "load",
                            .inputs = {{"current", id == "idle" ? Binding(Node(0)) : Binding(ParameterRef {"load"})}}};
            if (id == "loaded")
            {
                configure.depends_on = {"idle"};
            }
            plan.steps.push_back(std::move(configure));
            plan.steps.push_back({
                .id         = id,
                .type       = "measure",
                .inputs     = {{"current", OutputRef {set, "settled"}},
                               {"mode", StationRef {"mode"}},
                               {"tolerance", ParameterRef {"tolerance"}}},
                .depends_on = {set}
            });
        }
        plan.steps.push_back({.id = "release", .type = "cleanup", .phase = Phase::Cleanup});
        auto compiled = CompiledPlan::compile(std::move(plan), std::array {load, sample, cleanup});
        if (!compiled)
        {
            return std::unexpected(compiled.error());
        }
        Batch batch {
            .id          = Guid {}
                        .to_string(),
            .parameters  = {{"load", Node(flow.load)}, {"tolerance", Node(flow.tolerance)}},
            .stations    = {{"A", "DUT-A", {{"mode", Node(int(rack.a))}}, {{"meter", "virtualMeter"}}},
                                 {"B", "DUT-B", {{"mode", Node(int(rack.b))}}, {{"meter", "virtualMeter"}}}},
            .environment = *env,
            .debug       = std::move(debug),
            .journal     = std::move(store)
        };
        auto result  = execute(**compiled, std::move(batch), stop);
        auto drained = (*env)->close_until(SteadyClock::now() + 3s);
        if (!drained)
        {
            return std::unexpected(drained.error());
        }
        return result;
    }

    str history(const Store &store)
    {
        auto rows = take(store->history({.plan = "dc-dc", .limit = 6}));
        if (rows.empty())
        {
            return "暂无运行记录。保存流程与台架后，选择「运行双工位」。";
        }
        str summary;
        for (auto &info : rows)
        {
            auto trace = take(store->read(info.run));
            str  idle = "—", loaded = "—";
            int  completed = 0;
            for (auto &e : trace.entries)
            {
                auto step = *e.find("step")->as_string();
                if (step == "idle" || step == "loaded")
                {
                    if (auto value = e.find("outputs")->find("mean"))
                    {
                        ++completed;
                        (step == "idle" ? idle : loaded) =
                            std::format("{:.2f} V", *value->as_unsigned_integer() / 1000.);
                    }
                }
            }
            str state = info.state == RunState::Cancelled   ? "已取消"
                        : info.state == RunState::TimedOut  ? "超时"
                        : info.state != RunState::Completed ? "未完成"
                        : info.verdict == Verdict::Pass     ? "合格"
                                                            : "不合格";
            summary += std::format("工位 {}    {}    空载 {}    带载 {}    完成 {}/2    {}    {}\n\n", info.station,
                                   info.batch.substr(0, 8), idle, loaded, completed, state,
                                   info.cleanup_verified ? "清理已确认" : "待核验");
        }
        return summary;
    }
} // namespace Ate
