#include "ate.hpp"
#include <libsimple/core/io/atomic_file_writer.hpp>
#include <fstream>

namespace Ate
{
    Status publish(const fs::path &file, const Json &data)
    {
        auto w = AtomicFileWriter::create(Path {file.native()}, {.replace_existing = true});
        if (!w)
        {
            return std::unexpected(w.error());
        }
        auto text    = data.dump(2) + "\n";
        auto written = w->write({reinterpret_cast<const u8 *>(text.data()), text.size()});
        if (!written)
        {
            return written;
        }
        auto done = w->commit();
        if (!done.succeeded())
        {
            return std::unexpected(*done.error);
        }
        return {};
    }

    Json read_json(const fs::path &file)
    {
        std::ifstream input(file, std::ios::binary);
        if (!input)
        {
            throw std::runtime_error("无法读取 " + file.filename().string());
        }
        return Json::parse(input);
    }

    Project::Project(fs::path folder): root(fs::absolute(folder))
    {
        fs::create_directories(root);
        const auto flow = root / "sequence.json", rack = root / "bench.json";
        auto       number = [](const Json &field, int lo, int hi, int step)
        {
            if (!field.is_number_integer() || field < lo || field > hi || field.get<int>() % step)
            {
                throw std::runtime_error("工程参数无效，请检查电流、容差和台架配置");
            }
            return field.get<int>();
        };
        if (fs::exists(flow))
        {
            const auto data = read_json(flow);
            sequence = {number(data.at("load_mA"), 500, 3000, 500), number(data.at("tolerance_mV"), 100, 1000, 100)};
            saved_sequence = sequence;
        }
        else
        {
            take(save_flow());
        }
        if (fs::exists(rack))
        {
            const auto data = read_json(rack);
            bench           = {Scenario(number(data.at("A"), 0, 2, 1)), Scenario(number(data.at("B"), 0, 2, 1))};
            saved_bench     = bench;
        }
        else
        {
            take(save_bench());
        }
    }

    Status Project::save_flow()
    {
        auto done = publish(root / "sequence.json", {
                                                        {"load_mA",      sequence.load     },
                                                        {"tolerance_mV", sequence.tolerance}
        });
        if (done)
        {
            saved_sequence = sequence;
        }
        return done;
    }

    Status Project::save_bench()
    {
        auto done = publish(root / "bench.json", {
                                                     {"A", int(bench.a)},
                                                     {"B", int(bench.b)}
        });
        if (done)
        {
            saved_bench = bench;
        }
        return done;
    }
} // namespace Ate
