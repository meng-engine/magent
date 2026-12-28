// meng.agent.openbus: a program's subjects asked over a bus — by several at once, each in a conversation of their own and in
// the name the bus gives them.
import std;
import luban.xbus.node;
import luban.xbus.router;
import mcpplibs.mtest;
import meng.agent;
import meng.agent.openbus;
import openas;
import openbus;

using namespace mcpplibs::mtest;
namespace agent = meng::agent;
namespace xbus = luban::xbus;

namespace {

// Says who asks and how often they did.
class Counts final : public agent::Session {
public:
    explicit Counts(agent::Caller caller) : caller_(std::move(caller)) {}
    void request(std::string_view line, const agent::Reply& reply) override {
        const auto comma = line.find(',');
        const std::string number(line.substr(6, comma - 6));  // {"id":N,…
        reply(std::format(R"({{"re":{},"kind":"data","data":{{"who":"{}","most":"{}","asked":{}}}}})", number, caller_.actor, openas::name(caller_.most), ++asked_));
        reply(std::format(R"({{"re":{},"kind":"result","exitCode":0}})", number));
    }

private:
    agent::Caller caller_;
    int           asked_ = 0;
};

}  // namespace

UTest cases{"agent.openbus", [] {
    "a program is asked over the bus: each caller has a session, in the name the bus gives"_test = [] {
        const xbus::Address at{"local", (std::filesystem::temp_directory_path() / std::format("agent-openbus-{}", std::random_device{}())).string()};
        xbus::Router        router({.root = "host/test", .listen = {at}, .permissions = ::openbus::Permissions::all()});
        const auto          listening = router.listen();
        if (!listening) skip(listening.error());
        std::jthread runs([&](std::stop_token ends) {
            while (!ends.stop_requested()) router.run_once(20);
        });
        const auto node = [&](std::string name, std::string actor) {
            auto made = xbus::Node::connect({.name = std::move(name), .actor = std::move(actor), .router = at, .telemetry = false});
            expect(fatal(made.has_value())) << (made ? "" : made.error());
            return *made;
        };
        const auto      notes = node("notes", "program:notes"), ada = node("ada", "agent:ada"), bo = node("bo", "agent:bo");
        agent::Endpoint endpoint({.name = "notes", .session = [](const agent::Caller& caller) { return std::make_unique<Counts>(caller); }});
        std::jthread    serves([&](std::stop_token ends) {
            while (!ends.stop_requested()) endpoint.pump(), std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
        {
            const auto door = agent::openbus::offer(*notes, endpoint, {.path = "service/notes", .interface_name = "notes@1", .summary = "Notes",
                                                                        .most = [](const openas::Actor& actor) { return actor.name == "ada" ? openas::Effect::reversible : openas::Effect::read; }});
            expect(fatal(door.has_value())) << (door ? "" : door.error());
            const auto found = ada->resolve("**", "notes@1");
            expect(fatal(found.has_value() && found->size() == 1u));
            const std::string path = found->front().path;
            const auto asks = [&](const std::shared_ptr<xbus::Node>& who, std::string_view request) {
                const auto answered = who->call(path, request);
                std::string all = answered ? "" : std::string(answered.error().message);
                if (answered)
                    for (const std::string& record : *answered) all += record + "\n";
                return all;
            };
            const std::string first = asks(ada, R"({"op":"describe"})");
            expect(first.contains(R"("who":"agent:ada","most":"reversible","asked":1)") && first.contains("result")) << first;
            expect(asks(bo, R"({"op":"describe"})").contains(R"("who":"agent:bo","most":"read","asked":1)")) << "another has a session of their own";
            expect(asks(ada, R"({"op":"note.add"})").contains(R"("asked":2)")) << "and it goes on";
            expect(asks(ada, "describe").contains("op")) << "what is no request is said";
        }
        expect(!ada->call("service/notes", R"({"op":"describe"})").has_value()) << "gone with the door";
    };
}};
