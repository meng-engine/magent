// meng.agent.openbus — a program's subjects upon openbus (openbus.org's specification; Luban OS's bus): whoever may call
// there asks them, each request the body of a call and its records the replies. Who asks is the bus's word, not the
// request's.
//
//     auto node = luban::xbus::Node::connect({.name = "notes"});
//     auto door = meng::agent::openbus::offer(**node, endpoint, {.path = "service/notes"});
//     (*node)->call("service/notes", R"({"op":"describe"})");            // another program
//
// The conversations are the endpoint's (meng.agent, `admit`): served at the owner's own safe point, each caller with a
// session of its own, as those that come to it by its name.
export module meng.agent.openbus;

import std;
import openas;
import meng.agent;
import luban.xbus.node;

export namespace meng::agent::openbus {

struct Offer {
    std::string path;                                        // where on the bus
    std::string interface_name;                              // what the subjects speak ("openmui.tree@0.1"), found by it
    std::string summary;                                     // what it is, in a sentence
    // The most a caller may do here, unasked or asked; none given: what the program's own authority says.
    std::function<openas::Effect(const openas::Actor& actor)> most;
};

// Offered on the bus until this is gone; the node and the endpoint outlive it.
class Door {
public:
    Door(Door&&) noexcept;
    Door& operator=(Door&&) noexcept;
    ~Door();
    struct State;

private:
    friend std::expected<Door, std::string> offer(luban::xbus::Node& node, Endpoint& endpoint, Offer what);
    explicit Door(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};
[[nodiscard]] std::expected<Door, std::string> offer(luban::xbus::Node& node, Endpoint& endpoint, Offer what);

}  // namespace meng::agent::openbus
