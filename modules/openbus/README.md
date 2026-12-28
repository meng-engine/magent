# meng.agent.openbus

A program's subjects upon [openbus](https://github.com/luban-os/base/tree/main/specs/openbus): any program or agent of a system asks them there, each request the body of a call and its records the replies.

```cpp
auto node = luban::xbus::Node::connect({.name = "notes"});
auto door = meng::agent::openbus::offer(**node, endpoint, {.path = "service/notes", .interface_name = "openmui.tree@0.1"});
```

- The conversations are [`meng.agent`](../../.)'s endpoint's: served at the owner's own safe point, a session for each caller.
- Who asks is the bus's word. A request that names another is refused by the subject's session.
- `Offer::most` bounds what a caller may do here; without it the program's own authority decides alone.

## Experimental (release 0.1)

- **Target**: a program that has an endpoint is on the bus of Luban OS with one line, and found there by what it speaks.
- **Gap**: no program of Luban OS offers itself by it yet.
- **Limits**: a subject that says something without being asked (a change, a question) is asked again for it; the bus's own subscriptions are not used.
- **Graduation to preview**: a desktop and an application offer themselves in a run of Luban OS, and the same tasks pass there as at an endpoint.
