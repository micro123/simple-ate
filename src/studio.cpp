#include "ate.hpp"
#include <libsimple/native_gui/workbench_documents.hpp>
#include <libsimple/native_gui/automation_endpoint.hpp>
#include <libsimple/native_gui/ui_document.hpp>
#include <libsimple/native_gui/fluent.hpp>
#include <libsimple/native_gui/popup.hpp>
#include <libsimple/core/execution/task_scope.hpp>
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/runtime/app/command_line.hpp>
#include <clocale>
#include <format>
#include <iostream>

namespace Ate
{
    using namespace Simple::NativeGui;

    namespace
    {
        template <class T, class... Args>
        T *add(Container &parent, Args &&...args)
        {
            auto view = std::make_unique<T>(std::forward<Args>(args)...);
            auto ptr  = view.get();
            parent.append(std::move(view));
            return ptr;
        }

        const std::array<str, 3> keys   = {"sequence", "bench", "records"};
        const std::array<str, 3> titles = {"测试流程", "虚拟台架", "运行记录"};
        const std::array<str, 3> modes  = {"正常", "压降偏大", "读取超时"};

        template <class T>
        struct Edits
        {
            std::vector<T> versions;
            size_t         cursor {};

            void replace(T &target, T next)
            {
                if (next == target)
                {
                    return;
                }
                if (versions.empty())
                {
                    versions.push_back(target);
                }
                versions.resize(cursor + 1);
                versions.push_back(next);
                ++cursor;
                target = next;
            }

            void move(T &target, bool redo)
            {
                if (redo && cursor + 1 < versions.size())
                {
                    target = versions[++cursor];
                }
                else if (!redo && cursor > 0)
                {
                    target = versions[--cursor];
                }
            }
        };

        struct Page
        {
            u64             version = 1;
            ConnectionGroup events;
            TextBlock      *first {}, *second {}, *detail {};
        };

        void studio(Application &app, Project &project, const str &automation, bool dark)
        {
            auto  store   = take(Engine::ResultStore::open(Path {(project.root / "history.db").native()}));
            auto  log     = history(store);
            auto  palette = fluent_palette(dark);
            auto &window  = app.window();
            take(window.set_theme({.foreground = palette.text, .accent = palette.accent, .font_size = 15.0f}));
            take(window.set_background(palette.canvas));
            auto root = std::make_unique<Container>(Flow::Grid);
            take(root->set_grid_columns({GridTrack::pixels(224), GridTrack::star()}));
            take(root->set_grid_rows({GridTrack::automatic(), GridTrack::star(), GridTrack::automatic()}));
            take(root->set_layout({.padding = 12, .gap = 10}));
            auto top = add<Container>(*root, Flow::Wrap);
            take(top->set_layout({
                .padding     = {14, 11},
                .gap         = 9,
                .row         = 0,
                .column      = 0,
                .column_span = 2
            }));
            take(top->set_style({.background = palette.surface}));
            auto rail = add<Container>(*root, Flow::Scroll);
            take(rail->set_layout({.row = 1, .column = 0}));
            auto side = add<Container>(*rail);
            take(side->set_layout({.padding = 16, .gap = 10}));
            take(side->set_style({.background = palette.surface}));
            auto dock = add<DockLayout>(*root);
            take(dock->set_layout({.row = 1, .column = 1}));
            auto status = add<TextBlock>(*root, "就绪    ·    使用虚拟设备，未连接实机");
            take(status->set_layout({
                .padding     = {12, 8},
                .row         = 2,
                .column      = 0,
                .column_span = 2
            }));
            take(status->set_style(
                {.foreground = palette.secondary_text, .background = palette.surface, .font_size = 14.0f}));
            take(status->set_automation_id("Status"));
            auto dialog = add<ContentDialog>(*root);
            take(dialog->set_layout({.width = 530.0f, .height = 190.0f, .padding = 16}));
            auto question = add<TextBlock>(dialog->body());
            take(question->set_layout({.padding = 16}));
            take(question->set_automation_id("Question"));
            auto choices = add<Container>(dialog->body(), Flow::Row);
            take(choices->set_layout({.padding = 12, .gap = 10}));
            auto saveClose = add<Button>(*choices, "保存并关闭");
            auto discard   = add<Button>(*choices, "放弃修改");
            auto cancel    = add<Button>(*choices, "取消");
            for (auto *b : {saveClose, discard, cancel})
            {
                take(b->set_layout({.width = 126.0f, .min_height = 38.0f}));
            }
            take(saveClose->set_automation_id("SaveClose"));
            take(discard->set_automation_id("Discard"));
            take(cancel->set_automation_id("Cancel"));
            window.set_root(std::move(root));
            auto                               workspace = take(DockWorkspace::create(app, window, *dock));
            std::array<Page, 3>                pages;
            WorkbenchDocuments                 docs(window, *workspace);
            ConnectionGroup                    links;
            std::vector<std::function<void()>> actions;
            auto                               note = [&](str text)
            {
                take(status->set_text(std::move(text)));
            };
            auto label = [&](Container &parent, str value, float size, Color color, int weight = 400)
            {
                auto item = add<TextBlock>(parent, std::move(value));
                take(item->set_style({.foreground = color, .font_size = size, .font_weight = weight}));
                return item;
            };
            auto button = [&](Container &parent, str id, str text, std::function<void()> action, bool primary = false,
                              Page *page = nullptr)
            {
                auto b = add<Button>(parent, std::move(text));
                take(b->set_automation_id(id));
                float width = (&parent == top) ? (id == "Run"                        ? 126.f
                                                  : (id == "Debug" || id == "Close") ? 108.f
                                                                                     : 78.f)
                                               : (&parent == side ? 192.f : (&pages[0] == page ? 48.f : 134.f));
                take(b->set_layout({
                    .width   = width,
                    .height  = 38.0f,
                    .padding = {6, 5}
                }));
                take(apply_fluent_button(*b, palette, primary));
                take((page ? page->events : links)
                         .add(b->clicked.connect(
                             [&, action]
                             {
                                 actions.push_back(action);
                             })));
                return b;
            };
            auto dirty = [&](int i)
            {
                if (i == 0)
                {
                    return project.sequence != project.saved_sequence;
                }
                return i == 1 && project.bench != project.saved_bench;
            };
            auto save = [&](int i) -> Status
            {
                if (i == 0)
                {
                    return project.save_flow();
                }
                if (i == 1)
                {
                    return project.save_bench();
                }
                return {};
            };
            Edits<Sequence> flowEdits;
            Edits<Bench>    benchEdits;
            auto           &flow    = project.sequence;
            auto           &rack    = project.bench;
            auto            refresh = [&](int i)
            {
                auto &page = pages[i];
                if (!docs.contains(keys[i]))
                {
                    return;
                }
                if (i == 0)
                {
                    take(page.first->set_text(std::format("{:.1f} A", flow.load / 1000.)));
                    take(page.second->set_text(std::format("± {:.2f} V", flow.tolerance / 1000.)));
                    take(page.detail->set_text(
                        std::format("03    带载测量      {:.1f} A      ·      接受范围  {:.2f} 至 {:.2f} V",
                                    flow.load / 1000., 12 - flow.tolerance / 1000., 12 + flow.tolerance / 1000.)));
                }
                else if (i == 1)
                {
                    take(page.first->set_text(modes[int(rack.a)]));
                    take(page.second->set_text(modes[int(rack.b)]));
                }
                else
                {
                    take(page.first->set_text(log));
                }
                ++page.version;
                take(docs.changed(keys[i]));
            };
            auto open = [&](int i)
            {
                auto &page = pages[i];
                if (docs.contains(keys[i]))
                {
                    take(docs.activate(keys[i]));
                    return;
                }
                auto pane = std::make_unique<DockItem>();
                take(pane->set_key(keys[i]));
                take(pane->set_can_float(false));
                take(pane->set_can_auto_hide(false));
                auto scroll = add<Container>(*pane, Flow::Scroll);
                auto body   = add<Container>(*scroll);
                take(body->set_layout({.min_width = 590.0f, .padding = 24, .gap = 18}));
                label(*body,
                      i == 0   ? "DC-DC  /  输出电压测试"
                      : i == 1 ? "虚拟台架  /  双工位"
                               : "运行记录  /  本地历史",
                      24, palette.text, 600);
                auto section = [&](str title)
                {
                    auto box = add<Container>(*body);
                    take(box->set_style(
                        {.background = palette.surface, .border = palette.border, .border_width = 1.0f}));
                    take(box->set_layout({
                        .padding = {18, 15},
                        .gap     = 10
                    }));
                    label(*box, title, 14, palette.secondary_text, 600);
                    return box;
                };
                if (i == 0)
                {
                    auto steps = section("执行顺序    /    两个测试项共用负载设置与测量逻辑");
                    label(*steps, "01    初始化          读取工位配置，使用共享虚拟万用表", 16, palette.text);
                    label(*steps, "02    空载测量      0.0 A      ·      连续读取三次并取平均值", 16, palette.text);
                    page.detail = label(*steps, "", 16, palette.accent, 600);
                    label(*steps, "04    清理              结束模拟输出，确认资源已释放", 16, palette.text);
                    auto params = section("测试参数    /    标称电压 12.00 V");
                    for (int j : {0, 1})
                    {
                        auto row = add<Container>(*params, Flow::Row);
                        take(row->set_layout({.gap = 12}));
                        auto caption = label(*row, j ? "允许偏差" : "带载电流", 16, palette.text);
                        take(caption->set_layout({
                            .width   = 116.0f,
                            .padding = {0, 8}
                        }));
                        auto change = [&, j](int sign)
                        {
                            auto next = flow;
                            int &x    = j ? next.tolerance : next.load;
                            x         = std::clamp(x + sign * (j ? 100 : 500), j ? 100 : 500, j ? 1000 : 3000);
                            flowEdits.replace(flow, next);
                            refresh(0);
                        };
                        button(
                            *row, j ? "LessTolerance" : "LessLoad", "−",
                            [change]
                            {
                                change(-1);
                            },
                            false, &page);
                        auto value = label(*row, "", 18, palette.text, 600);
                        take(value->set_layout({
                            .width   = 100.0f,
                            .padding = {6, 6}
                        }));
                        take(value->set_automation_id(j ? "Tolerance" : "Load"));
                        (j ? page.second : page.first) = value;
                        button(
                            *row, j ? "MoreTolerance" : "MoreLoad", "+",
                            [change]
                            {
                                change(1);
                            },
                            false, &page);
                        auto hint = label(*row, j ? "每次 0.10 V" : "每次 0.5 A", 14, palette.secondary_text);
                        take(hint->set_layout({
                            .padding = {4, 9}
                        }));
                    }
                }
                else if (i == 1)
                {
                    label(*body, "共用虚拟万用表，采集期间独占。每个工位可独立选择带载输入。", 15,
                          palette.secondary_text);
                    for (int j : {0, 1})
                    {
                        auto box   = section(j ? "工位 B    /    DUT-B" : "工位 A    /    DUT-A");
                        auto value = label(*box, "", 21, palette.accent, 600);
                        take(value->set_automation_id(j ? "ModeB" : "ModeA"));
                        (j ? page.second : page.first) = value;
                        auto row                       = add<Container>(*box, Flow::Row);
                        for (int k : {0, 1, 2})
                        {
                            button(
                                *row, str(j ? "B" : "A") + std::to_string(k), modes[k],
                                [&, j, k]
                                {
                                    auto next             = rack;
                                    (j ? next.b : next.a) = Scenario(k);
                                    benchEdits.replace(rack, next);
                                    refresh(1);
                                },
                                false, &page);
                        }
                    }
                    label(*body, "压降偏大时再降低 0.50 V。超时发生在带载第 2 次读取。", 14, palette.secondary_text);
                }
                else
                {
                    auto list  = section("只读    /    按登记时间倒序显示最近 6 条工位记录");
                    page.first = label(*list, log, 15, palette.text);
                    take(page.first->set_automation_id("History"));
                }
                WorkbenchDocumentSource source;
                source.read = [&, i]() -> Result<WorkbenchDocumentState>
                {
                    return WorkbenchDocumentState {pages[i].version, (dirty(i) ? "•  " : "") + titles[i], dirty(i),
                                                   i != 2};
                };
                if (i != 2)
                {
                    source.save = [&, i](u64) -> Result<std::optional<TaskHandle<void>>>
                    {
                        if (auto r = save(i); !r)
                        {
                            return std::unexpected(r.error());
                        }
                        return std::nullopt;
                    };
                }
                take(docs.register_document(std::move(pane), std::move(source)));
                refresh(i);
                take(docs.activate(keys[i]));
            };
            auto                                  scope = take(TaskScope::create(app.runtime().task_environment()));
            std::optional<TaskHandle<str>>        job;
            TaskCompletionConnection              completion;
            std::shared_ptr<Engine::DebugSession> debugger;
            StopSource                            stop;
            std::optional<u64>                    paused;
            auto                                  runBatch = [&](bool debug)
            {
                if (job || docs.busy())
                {
                    return;
                }
                if (dirty(0) || dirty(1))
                {
                    note("请先保存流程和台架，运行将使用已保存的参数。");
                    return;
                }
                if (debug)
                {
                    debugger = std::make_shared<Engine::DebugSession>(std::vector<Engine::Breakpoint> {
                        {"loaded", Engine::Boundary::Before, "A"}
                    });
                }
                stop = StopSource {};
                job  = take(scope->submit(
                    [flow, rack, store, debugger, token = stop.get_token()]() -> Result<str>
                    {
                        auto result = run(flow, rack, store, token, debugger);
                        if (!result)
                        {
                            return std::unexpected(result.error());
                        }
                        return history(store);
                    }));
                note(debug ? "正在调试    ·    工位 A 将在带载测量前暂停"
                           : "正在执行    ·    两个工位使用已保存的参数");
                completion =
                    take(job->connect_completion(app.runtime().main_executor()->post_target(),
                                                 {.run =
                                                      [&]
                                                  {
                                                      actions.push_back(
                                                          [&]
                                                          {
                                                              auto result = job->take_result();
                                                              job.reset();
                                                              completion.disconnect();
                                                              debugger.reset();
                                                              paused.reset();
                                                              if (!result)
                                                              {
                                                                  note(result.error().message);
                                                                  return;
                                                              }
                                                              log = std::move(*result);
                                                              refresh(2);
                                                              if (!docs.busy())
                                                              {
                                                                  open(2);
                                                              }
                                                              note("执行已结束    ·    请查看本批判定及清理状态");
                                                          });
                                                  },
                                                  .reject = [](Error) {}}));
            };
            auto saveCurrent = [&]
            {
                if (docs.busy())
                {
                    return;
                }
                for (int i : {0, 1})
                {
                    if (docs.active() == keys[i])
                    {
                        auto result = save(i);
                        if (result)
                        {
                            refresh(i);
                        }
                        note(result ? titles[i] + "已保存" : result.error().message);
                        return;
                    }
                }
                note("当前没有可保存的文档");
            };
            auto closeCurrent = [&]
            {
                if (!docs.active().empty())
                {
                    take(docs.request_close(docs.active()));
                }
            };
            auto brand = label(*top, "Simple ATE   /   Studio", 20, palette.accent, 700);
            take(brand->set_layout({
                .width   = 204.0f,
                .padding = {1, 5}
            }));
            auto saveButton  = button(*top, "Save", "保存", saveCurrent);
            auto closeButton = button(*top, "Close", "关闭文档", closeCurrent);
            auto play        = button(
                *top, "Run", "运行双工位",
                [&]
                {
                    runBatch(false);
                },
                true);
            auto debug  = button(*top, "Debug", "断点调试",
                                 [&]
                                 {
                                    runBatch(true);
                                 });
            auto resume = [&](Engine::Resume command)
            {
                if (!paused)
                {
                    return;
                }
                take(debugger->resume(*paused, command));
                paused.reset();
                note("继续执行，等待工位完成");
            };
            auto step    = button(*top, "Step", "单步",
                                  [&]
                                  {
                                   resume(Engine::Resume::Step);
                                  });
            auto proceed = button(*top, "Continue", "继续",
                                  [&]
                                  {
                                      resume(Engine::Resume::Continue);
                                  });
            auto halt    = button(*top, "Stop", "停止",
                                  [&]
                                  {
                                   stop.request_stop();
                                   paused.reset();
                                   note("已请求停止    ·    等待在途操作和清理完成");
                                  });
            take(links.add(window.register_shortcut(take(KeyGesture::parse("Ctrl+S")),
                                                    [&]
                                                    {
                                                        actions.push_back(saveCurrent);
                                                    })));
            take(links.add(window.register_shortcut(take(KeyGesture::parse("Ctrl+W")),
                                                    [&]
                                                    {
                                                        actions.push_back(closeCurrent);
                                                    })));
            label(*side, "测试工程", 14, palette.secondary_text, 600);
            label(*side, "DC-DC   /   12 V", 20, palette.text, 600);
            auto home = button(*side, keys[0], titles[0],
                               [&]
                               {
                                   open(0);
                               });
            for (int i : {1, 2})
            {
                button(*side, keys[i], titles[i],
                       [&, i]
                       {
                           open(i);
                       });
            }
            auto edit = [&](bool redo)
            {
                if (docs.busy())
                {
                    return;
                }
                if (docs.active() == keys[0])
                {
                    flowEdits.move(flow, redo);
                    refresh(0);
                }
                if (docs.active() == keys[1])
                {
                    benchEdits.move(rack, redo);
                    refresh(1);
                }
            };
            auto controls = add<Container>(*side, Flow::Row);
            auto undo     = button(*controls, "Undo", "撤销",
                                   [&]
                                   {
                                   edit(false);
                                   });
            auto redo     = button(*controls, "Redo", "重做",
                                   [&]
                                   {
                                   edit(true);
                                   });
            for (auto b : {undo, redo})
            {
                take(b->set_layout({.width = 92.0f, .height = 36.0f}));
            }
            take(links.add(window.register_shortcut(take(KeyGesture::parse("Ctrl+Z")),
                                                    [&]
                                                    {
                                                        actions.push_back(
                                                            [&]
                                                            {
                                                                edit(false);
                                                            });
                                                    })));
            take(links.add(window.register_shortcut(take(KeyGesture::parse("Ctrl+Y")),
                                                    [&]
                                                    {
                                                        actions.push_back(
                                                            [&]
                                                            {
                                                                edit(true);
                                                            });
                                                    })));
            button(*side, "Split", "向下拆分当前页",
                   [&]
                   {
                       if (docs.busy() || docs.active().empty())
                       {
                           return;
                       }
                       auto key = docs.active();
                       take(workspace->move("main", {key}, "main", {.side = Docking::Side::Bottom},
                                            workspace->revision()));
                       take(docs.activate(key));
                       note("已向下拆分，拖动页签可重新合并");
                   });
            auto head = label(*side, "运行环境", 14, palette.secondary_text, 600);
            take(head->set_layout({
                .margin = {0, 16, 0, 0}
            }));
            label(*side, "本地仿真   ·   2 工位", 15, palette.text);
            label(*side, "共享仪表   /   1 台", 15, palette.secondary_text);
            label(*side, "调试断点", 14, palette.secondary_text, 600);
            label(*side, "工位 A   ·   带载测量前", 15, palette.text);
            std::optional<WorkbenchClosePrompt> prompt;
            auto                                decision = WorkbenchCloseDecision::Cancel;
            bool                                quitting = false;
            for (auto [control, choice] : {
                     std::pair {cancel,    WorkbenchCloseDecision::Cancel },
                     {saveClose, WorkbenchCloseDecision::Save   },
                     {discard,   WorkbenchCloseDecision::Discard}
            })
            {
                take(links.add(control->clicked.connect(
                    [&, choice]
                    {
                        decision = choice;
                        dialog->complete(DialogResult::Primary);
                    })));
            }
            auto confirm = [&](str message)
            {
                decision = WorkbenchCloseDecision::Cancel;
                take(question->set_text(std::move(message)));
                take(saveClose->set_visibility(prompt ? Visibility::Visible : Visibility::Collapsed));
                take(dialog->show_async(*home,
                                        [&](DialogResult)
                                        {
                                            if (prompt)
                                            {
                                                take(docs.resolve_close(*prompt, decision));
                                                prompt.reset();
                                            }
                                            else if (decision == WorkbenchCloseDecision::Discard)
                                            {
                                                quitting = true;
                                                app.request_close();
                                            }
                                        }));
                actions.push_back(
                    [&]
                    {
                        if (dialog->is_open())
                        {
                            window.focus(cancel->id());
                        }
                    });
            };
            take(links.add(docs.confirmation_requested.connect(
                [&](const WorkbenchClosePrompt &p)
                {
                    prompt = p;
                    confirm(p.state.title + " 有未保存的修改。如何关闭？");
                })));
            take(links.add(docs.closed.connect(
                [&](const WorkbenchCloseResult &r)
                {
                    if (!r.status)
                    {
                        note(r.status.error().kind == ErrorKind::Cancelled ? "已取消关闭" : r.status.error().message);
                        return;
                    }
                    for (int i : {0, 1, 2})
                    {
                        if (keys[i] == r.key)
                        {
                            pages[i] = Page {};
                            if (i == 0)
                            {
                                flow      = project.saved_sequence;
                                flowEdits = {};
                            }
                            if (i == 1)
                            {
                                rack       = project.saved_bench;
                                benchEdits = {};
                            }
                            note(titles[i] + "已关闭");
                        }
                    }
                })));
            const auto file = project.root / "workspace.json";
            take(links.add(window.close_requested.connect(
                [&](WindowCloseRequest &request)
                {
                    if (job || docs.busy() || dialog->is_open())
                    {
                        request.reject("请先结束执行或文档操作");
                        note("请先结束执行或完成当前文档操作");
                        return;
                    }
                    if (!quitting && (dirty(0) || dirty(1)))
                    {
                        request.reject("工程尚未保存");
                        confirm("放弃所有未保存的修改并退出 Studio？");
                        return;
                    }
                    Json list = Json::array();
                    for (auto &key : keys)
                    {
                        if (docs.contains(key))
                        {
                            list.push_back(key);
                        }
                    }
                    auto snapshot = workspace->snapshot();
                    if (!snapshot)
                    {
                        request.reject(snapshot.error().message);
                        note(snapshot.error().message);
                        return;
                    }
                    auto serialized = serialize_dock_workspace(*snapshot);
                    if (!serialized)
                    {
                        request.reject(serialized.error().message);
                        note(serialized.error().message);
                        return;
                    }
                    auto saved = publish(file, {
                                                   {"pages",  list                    },
                                                   {"active", docs.active()           },
                                                   {"layout", Json::parse(*serialized)}
                    });
                    if (!saved)
                    {
                        request.reject(saved.error().message);
                        note(saved.error().message);
                        quitting = false;
                    }
                })));
            str restoreKey;
            take(links.add(docs.restored.connect(
                [&](const WorkbenchRestoreResult &r)
                {
                    if (!r.status)
                    {
                        note(r.status.error().message);
                        return;
                    }
                    if (docs.contains(restoreKey))
                    {
                        take(docs.activate(restoreKey));
                    }
                    note("已恢复工作区    ·    本地仿真");
                })));
            if (fs::exists(file))
            {
                auto data = read_json(file);
                for (const auto &key : data.at("pages"))
                {
                    for (int i : {0, 1, 2})
                    {
                        if (key == keys[i])
                        {
                            open(i);
                        }
                    }
                }
                restoreKey = data.at("active").get<str>();
                take(docs.restore(take(parse_dock_workspace(data.at("layout").dump()))));
            }
            else
            {
                open(0);
                open(1);
                open(2);
                open(0);
            }
            take(links.add(app.updating.connect(
                [&]
                {
                    for (auto &action : std::exchange(actions, {}))
                    {
                        try
                        {
                            action();
                        }
                        catch (const std::exception &e)
                        {
                            note(e.what());
                        }
                    }
                    docs.update();
                    if (debugger && !paused && !stop.stop_requested())
                    {
                        auto frame = debugger->wait("A", SteadyClock::now());
                        if (frame)
                        {
                            paused     = frame->id;
                            auto phase = frame->boundary == Engine::Boundary::Before ? "带载测量前" : "带载测量后";
                            note(std::format(
                                "已暂停    ·    工位 A    /    {}    ·    {:.1f} A    ·    允许偏差 ± {:.2f} V", phase,
                                *frame->inputs.at("current").as_signed_integer() / 1000.,
                                *frame->inputs.at("tolerance").as_signed_integer() / 1000.));
                        }
                    }
                    const bool sequence = docs.active() == keys[0], bench = docs.active() == keys[1];
                    take(undo->set_enabled(!docs.busy() &&
                                           ((sequence && flowEdits.cursor) || (bench && benchEdits.cursor))));
                    take(redo->set_enabled(!docs.busy() &&
                                           ((sequence && flowEdits.cursor + 1 < flowEdits.versions.size()) ||
                                            (bench && benchEdits.cursor + 1 < benchEdits.versions.size()))));
                    take(saveButton->set_enabled(!docs.busy() &&
                                                 (docs.active() == keys[0] || docs.active() == keys[1])));
                    take(closeButton->set_enabled(!docs.busy() && !docs.active().empty()));
                    take(play->set_enabled(!job && !docs.busy()));
                    take(debug->set_enabled(!job && !docs.busy()));
                    take(step->set_enabled(paused.has_value()));
                    take(proceed->set_enabled(paused.has_value()));
                    take(halt->set_enabled(job && !stop.stop_requested()));
                })));
            std::unique_ptr<AutomationEndpoint> endpoint;
            if (!automation.empty())
            {
                endpoint = take(AutomationEndpoint::start(app, {.application_id          = automation,
                                                                .allow_input             = true,
                                                                .allow_read_content      = true,
                                                                .allow_actions           = true,
                                                                .allow_window_management = true,
                                                                .allow_screenshots       = true}));
            }
            take(app.run());
            scope->request_stop();
        }
    } // namespace
} // namespace Ate

int main()
try
{
    using namespace Ate;
    using namespace Simple::NativeGui;
    std::setlocale(LC_CTYPE, "");
    str               path = "ate-project", automation;
    bool              dark = false;
    CommandLineParser args;
    take(args.add_option("project", path, 0, "PATH", "Local DC-DC project folder"));
    take(args.add_option("automation", automation, 0, "ID", "Local test endpoint"));
    take(args.add_flag("dark", dark, 0, "Use dark theme"));
    take(args.parse(take(CommandLineArguments::current_process())));
    Project project(fs::u8path(path));
    take(register_ui_controls());
    ApplicationOptions options;
    options.window.title  = "Simple ATE Studio";
    options.window.width  = 1140;
    options.window.height = 740;
    auto app              = take(Application::create(options));
    studio(*app, project, automation, dark);
    take(app->shutdown());
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << "\n";
    return 1;
}
