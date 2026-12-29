// meng.agent:exchange — requests over one conversation, and the records that answer each: whoever passes others' requests on
// to a subject elsewhere, over any connection, has their answers apart, in whatever order they come.
//
//     agent::Exchange exchange;
//     connection.send(*exchange.ask(request, [&](std::string_view record, bool last) { … }));
//     exchange.hear(connection.receive());          // bytes as they come, lines wherever they break
export module meng.agent:exchange;

import std;

export namespace meng::agent {

class Exchange {
public:
    // A record of the request's answer; `last`: its result, and nothing follows.
    using Heard = std::function<void(std::string_view record, bool last)>;

    // The line to send, with its newline: the request with a `re` of its own, which each record of its answer repeats. Error:
    // why it is no request (it is no object with an `op`, or it has a `re` already).
    [[nodiscard]] std::expected<std::string, std::string> ask(std::string_view request, Heard heard);
    // What came: each whole line of it goes to the request it answers. One that answers nothing asked here is passed over.
    void hear(std::string_view bytes);
    // Nothing more comes: each request that waits is told so with a result of its own, `why` its error.
    void end(std::string_view why);
    [[nodiscard]] std::size_t waiting() const noexcept { return asked_.size(); }

private:
    std::uint64_t                last_ = 0;
    std::map<std::uint64_t, Heard> asked_;
    std::string                  rest_;  // of a line that is not whole yet
};

}  // namespace meng::agent
