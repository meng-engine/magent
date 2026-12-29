// meng.agent's endpoint with no interface and no game behind it: a session
// that answers lines, found by name, served at the owner's own safe point.
import std;
import meng.agent;
import openas;
import mlibs.testing;
import mcpplibs.mtest;

using namespace mlibs::testing;
using namespace mcpplibs::mtest;
namespace agent = meng::agent;

namespace {

// Answers each line with two: what it heard, then how many it has heard.
class Echo final : public agent::Session {
public:
    explicit Echo(int& polls) : polls_(polls) {}
    void request(std::string_view line, const agent::Reply& reply) override {
        reply(std::format("heard {}", line));
        reply(std::format("count {}", ++heard_));
    }
    void poll() override { ++polls_; }

private:
    int  heard_ = 0;
    int& polls_;
};

bool unsupported(const std::expected<void, std::string>& started) {
    if (started || started.error().find("not supported") == std::string::npos) return false;
    std::println("    skipped: local endpoints are not supported here ({})", started.error());
    return true;
}

// The next line, the endpoint pumped meanwhile (the owner's safe point is this loop).
std::optional<std::string> next(agent::Endpoint& endpoint, agent::Connection& connection) {
    for (int turn = 0; turn < 2000; ++turn) {
        endpoint.pump();
        auto got = connection.receive(std::chrono::milliseconds(1));  // the shortest wait still reads
        if (!got) return std::nullopt;
        if (*got) return **got;
    }
    return std::nullopt;
}

}  // namespace

UTest cases{"agent.endpoint", [] {
    "a conversation brought to the endpoint, whoever is at its other end said by who brought it; nothing listens"_test = [] {
        // The two ends of a wire in this process.
        struct Line {
            std::mutex              lock;
            std::condition_variable said;
            std::string             in, out;
            bool                    over = false;
        };
        class End final : public agent::Wire {
        public:
            explicit End(std::shared_ptr<Line> line) : line_(std::move(line)) {}
            std::string read() override {
                std::unique_lock held(line_->lock);
                line_->said.wait(held, [&] { return line_->over || !line_->in.empty(); });
                return line_->over ? std::string() : std::exchange(line_->in, {});
            }
            bool write(std::string_view bytes) override {
                const std::scoped_lock held(line_->lock);
                line_->out += bytes;
                return !line_->over;
            }
            void shutdown() override {
                {
                    const std::scoped_lock held(line_->lock);
                    line_->over = true;
                }
                line_->said.notify_all();
            }

        private:
            std::shared_ptr<Line> line_;
        };
        int             polls = 0;
        agent::Caller   asked;
        agent::Endpoint endpoint({.name = "world-brought", .session = [&](const agent::Caller& caller) {
            asked = caller;
            return std::make_unique<Echo>(polls);
        }});
        const auto line = std::make_shared<Line>();
        endpoint.admit(std::make_unique<End>(line), {.actor = "agent:ada", .most = openas::Effect::reversible});
        expect(!endpoint.listening() && endpoint.connections() == 1u);
        const auto says = [&](std::string_view text) {
            {
                const std::scoped_lock held(line->lock);
                line->in = text;
            }
            line->said.notify_all();
        };
        const auto until = [&](auto is_so) {
            for (int turn = 0; turn < 2000 && !is_so(); ++turn) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        };
        std::size_t served = 0;
        says("one\ntw");
        until([&] { return (served += endpoint.pump()) >= 1; });
        expect(eq(served, 1u));
        expect(asked.actor == "agent:ada" && asked.most == openas::Effect::reversible) << "the session is told, not the request";
        {
            const std::scoped_lock held(line->lock);
            expect(line->out == "heard one\ncount 1\n") << line->out;
        }
        says("o\n");
        until([&] { return (served += endpoint.pump()) >= 2; });
        expect(eq(served, 2u)) << "a line that came in two pieces is one request";
        End(line).shutdown();
        until([&] { return endpoint.pump(), endpoint.connections() == 0; });
        expect(endpoint.connections() == 0u) << "over with its wire";
    };

    "a program found by name answers lines at its own safe point, a session a connection"_test = [] {
        const auto directory = scratch_dir("agent-kernel");
        int polls = 0;
        agent::Endpoint endpoint({.name = "world-test", .directory = directory, .app = "org.example.world", .interface_name = "example.world@1",
                                  .spec = "0.1", .session = [&](const auto&) { return std::make_unique<Echo>(polls); }});
        auto started = endpoint.start();
        if (unsupported(started)) return;
        expect(fatal(started.has_value())) << (started ? "" : started.error());
        expect(endpoint.listening() && endpoint.name() == "world-test");

        const auto found = agent::list(directory);
        expect(fatal(found.size() == 1u));
        expect(found[0].name == "world-test" && found[0].app == "org.example.world" && found[0].interface_name == "example.world@1");

        auto first = agent::Connection::connect("world-test", directory);
        auto second = agent::Connection::connect("world-test", directory);
        expect(fatal(first.has_value() && second.has_value()));
        expect(first->send("one").has_value() && second->send("alpha").has_value() && first->send("two").has_value());
        expect(next(endpoint, *first) == "heard one");
        expect(next(endpoint, *first) == "count 1");
        expect(next(endpoint, *first) == "heard two");
        expect(next(endpoint, *first) == "count 2") << "a connection keeps its session";
        expect(next(endpoint, *second) == "heard alpha");
        expect(next(endpoint, *second) == "count 1") << "another connection has a session of its own";
        expect(polls > 0) << "sessions are polled each pump";
        int sessions = 0;
        endpoint.each_session([&](agent::Session&) { ++sessions; });
        expect(eq(sessions, 2));

        endpoint.stop();
        expect(!endpoint.listening());
        expect(agent::list(directory).empty()) << "the descriptor goes with the endpoint";
        expect(!agent::Connection::connect("world-test", directory).has_value());
    };

    "on the loopback too: the secret first, else the connection is closed unanswered"_test = [] {
        const auto directory = scratch_dir("agent-kernel-loopback");
        int polls = 0;
        agent::Endpoint endpoint({.name = "world-loopback", .directory = directory, .app = "org.example.world",
                                  .session = [&](const auto&) { return std::make_unique<Echo>(polls); }, .loopback = 0});
        auto started = endpoint.start();
        if (unsupported(started)) return;
        expect(fatal(started.has_value())) << (started ? "" : started.error());
        const auto port = endpoint.loopback_port();
        expect(fatal(port.has_value() && *port > 0));
        expect(endpoint.secret().size() == 32u) << "a secret for the loopback";
        expect(std::filesystem::exists(directory / "world-loopback.secret"));

        auto trusted = agent::Connection::connect_loopback(*port, endpoint.secret());
        expect(fatal(trusted.has_value())) << (trusted ? "" : trusted.error());
        expect(trusted->send("hello").has_value());
        expect(next(endpoint, *trusted) == "heard hello");

        auto stranger = agent::Connection::connect_loopback(*port, "not the secret");
        if (stranger) {
            (void)stranger->send("hello");
            expect(!next(endpoint, *stranger).has_value()) << "no answer without the secret";
        }
        endpoint.stop();
        expect(!std::filesystem::exists(directory / "world-loopback.secret")) << "the secret goes with the endpoint";
    };

    "its directory removed while it ran: stop() still returns (red 146)"_test = [] {
        const auto directory = scratch_dir("agent-kernel-removed");
        int polls = 0;
        auto endpoint = std::make_unique<agent::Endpoint>(
            agent::EndpointOptions{.name = "world-removed", .directory = directory, .session = [&](const auto&) { return std::make_unique<Echo>(polls); }});
        auto started = endpoint->start();
        if (unsupported(started)) return;
        expect(fatal(started.has_value())) << (started ? "" : started.error());
        std::filesystem::remove_all(directory);
        // Beside the case, so that a stop that never returns fails it rather than holding the program.
        std::promise<void> stopped;
        auto returned = stopped.get_future();
        std::thread([held = endpoint.get(), stopped = std::move(stopped)] mutable {
            held->stop();
            stopped.set_value();
        }).detach();
        const bool ended = returned.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        expect(ended) << "stop() returned with its name gone";
        if (!ended) {
            (void)endpoint.release();  // still stopping: left to that thread
            return;
        }
        expect(!endpoint->listening());
    };

    "its name taken by another while it ran: stop() still returns, and the other goes on"_test = [] {
        const auto directory = scratch_dir("agent-kernel-taken");
        int polls = 0;
        const auto named = [&] {
            return std::make_unique<agent::Endpoint>(agent::EndpointOptions{.name = "world-taken", .directory = directory, .session = [&](const auto&) { return std::make_unique<Echo>(polls); }});
        };
        auto first = named();
        auto started = first->start();
        if (unsupported(started)) return;
        expect(fatal(started.has_value())) << (started ? "" : started.error());
        std::filesystem::remove_all(directory);
        auto second = named();
        const auto began = second->start();
        expect(fatal(began.has_value())) << (began ? "" : began.error());
        std::promise<void> stopped;
        auto returned = stopped.get_future();
        std::thread([held = first.get(), stopped = std::move(stopped)] mutable {
            held->stop();
            stopped.set_value();
        }).detach();
        const bool ended = returned.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        expect(ended) << "stop() returned with its name another's";
        if (!ended) {
            (void)first.release();  // still stopping: left to that thread
            return;
        }
        auto client = agent::Connection::connect("world-taken", directory);
        expect(fatal(client.has_value())) << (client ? "" : client.error());
        expect(client->send("hello").has_value() && next(*second, *client) == "heard hello") << "the other answers at the name";
        expect(agent::list(directory).size() == 1u) << "and is still found by it";
    };

    "a name of its own: the application's id, else a default"_test = [] {
        agent::Endpoint named({.app = "org.example.notes"});
        expect(named.name() == "org.example.notes");
        agent::Endpoint bare({});
        expect(bare.name() == "openmui-app");
    };

    "a request that has no result yet is not one that was done"_test = [] {
        int  polls = 0;
        Echo echo(polls);
        const agent::Answered answered = agent::answer_to(echo, "silence", std::chrono::milliseconds(5));
        expect(!answered.finished && answered.exit_code != openas::exit_code::done && answered.records.size() == 2 && polls > 0) << answered.exit_code;
    };
}};
