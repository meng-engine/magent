module meng.agent.openbus;

import std;
import openas;
import meng.agent;
import openbus;
import luban.xbus.node;

namespace meng::agent::openbus {

namespace {

using luban::xbus::Call;

// One caller's conversation: their calls go in as lines, and each record comes out to the call it answers.
struct Conversation {
    std::mutex              mutex;
    std::condition_variable said;
    std::string             in;
    bool                    over = false;
    Exchange                exchange;

    void ask(const Call& call) {
        {
            const std::scoped_lock held(mutex);
            const auto line = over ? std::unexpected(std::string("the program is going")) : exchange.ask(call.body(), [call](std::string_view record, bool last) {
                (void)call.reply(record);
                if (last) (void)call.end();
            });
            if (!line) return void(call.fail(::openbus::ErrorCode::malformed, line.error()));
            in += *line;
        }
        said.notify_one();
    }
    void end() {
        {
            const std::scoped_lock held(mutex);
            if (std::exchange(over, true)) return;
            exchange.end("the program ended the conversation");
        }
        said.notify_all();
    }
};

class BusWire final : public Wire {
public:
    explicit BusWire(std::shared_ptr<Conversation> of) : of_(std::move(of)) {}
    ~BusWire() override { of_->end(); }
    std::string read() override {
        std::unique_lock held(of_->mutex);
        of_->said.wait(held, [&] { return of_->over || !of_->in.empty(); });
        return of_->over ? std::string() : std::exchange(of_->in, {});
    }
    bool write(std::string_view bytes) override {
        const std::scoped_lock held(of_->mutex);
        if (!of_->over) of_->exchange.hear(bytes);
        return !of_->over;
    }
    void shutdown() override { of_->end(); }

private:
    std::shared_ptr<Conversation> of_;
};

}  // namespace

struct Door::State {
    luban::xbus::Node& node;
    Endpoint&          endpoint;
    Offer              what;
    std::mutex         mutex;
    // By the node that calls and on whose behalf: another program, or the same for another, has a session of its own.
    std::map<std::pair<std::string, std::string>, std::shared_ptr<Conversation>> all;

    void called(const Call& call) {
        const auto actor = openas::parse(call.actor());
        if (!actor) return void(call.fail(::openbus::ErrorCode::denied, std::format("`{}` is no actor", call.actor())));
        std::shared_ptr<Conversation> conversation;
        {
            const std::scoped_lock held(mutex);
            auto& one = all[{call.from(), call.actor()}];
            const bool ended = one && [&] { const std::scoped_lock its(one->mutex); return one->over; }();
            if (!one || ended) {
                one = std::make_shared<Conversation>();
                endpoint.admit(std::make_unique<BusWire>(one), {.actor = call.actor(), .most = what.most ? what.most(*actor) : openas::Effect::external});
            }
            conversation = one;
        }
        conversation->ask(call);
    }
};

Door::Door(std::shared_ptr<State> state) : state_(std::move(state)) {}
Door::Door(Door&&) noexcept = default;
Door& Door::operator=(Door&&) noexcept = default;
Door::~Door() {
    if (!state_) return;
    state_->node.withdraw(state_->what.path);
    const std::scoped_lock held(state_->mutex);
    for (const auto& [who, one] : state_->all) one->end();
}

std::expected<Door, std::string> offer(luban::xbus::Node& node, Endpoint& endpoint, Offer what) {
    luban::xbus::OfferOptions how{.verb = what.path.substr(what.path.rfind('/') + 1)};
    if (!what.interface_name.empty()) how.interfaces.push_back(what.interface_name);
    if (!what.summary.empty()) how.properties.emplace_back("summary", what.summary);
    const std::string path = what.path;
    auto state = std::make_shared<Door::State>(node, endpoint, std::move(what));
    if (auto offered = node.offer(path, std::move(how), [weak = std::weak_ptr(state)](Call call) {
            if (const auto held = weak.lock()) held->called(call);
            else (void)call.fail(::openbus::ErrorCode::gone, "the program is going");
        }); !offered)
        return std::unexpected(std::format("`{}` on the bus: {}", path, offered.error().message));
    return Door(std::move(state));
}

}  // namespace meng::agent::openbus
