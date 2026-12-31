// discutere-worker register
// discutere-worker send <返信の JSON>
#include <cstdio>
#include <exception>
#include <string>

#include "base/env.hpp"
#include "worker_home/callback.hpp"

namespace {

di::worker_home::Outcome run(int argc, char** argv) {
    const di::worker_home::Context context{di::env::snapshot(), di::http::fetch};
    const std::string command = argc > 1 ? argv[1] : "";
    if (command == "register" && argc == 2) return di::worker_home::register_worker(context);
    if (command == "send" && argc == 3) return di::worker_home::send_reply(context, argv[2]);
    return {1, "usage: discutere-worker register | discutere-worker send <reply.json>"};
}

} // namespace

int main(int argc, char** argv) {
    di::worker_home::Outcome outcome;
    try {
        outcome = run(argc, argv);
    } catch (const std::exception& e) {
        outcome = {1, std::string("[worker] ") + e.what()};
    }
    std::fprintf(outcome.exit_code == 0 ? stdout : stderr, "%s\n", outcome.message.c_str());
    return outcome.exit_code;
}
