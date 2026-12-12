#include "argonc/frontend/SourceManager.hpp"

#include <cassert>
#include <stdexcept>
#include <string>

int main() {
    using namespace argonc::frontend;

    SourceManager sources;
    const SourceFileId first = sources.addSource(
        "main.argon",
        "fn main()\n    log: \"hello\"\r\n\n"
    );
    assert(first.valid());
    assert(sources.sourceCount() == 1);

    const SourceFile* file = sources.getSource(first);
    assert(file != nullptr);
    assert(file->name == "main.argon");
    assert(sources.findSource("main.argon") == file);
    assert(sources.findSource("missing.argon") == nullptr);

    const auto start = sources.getLocation(first, 0);
    assert(start && start->line == 1 && start->column == 1);
    const std::size_t secondLineOffset = std::string("fn main()\n").size();
    const auto secondLine = sources.getLocation(first, secondLineOffset);
    assert(secondLine && secondLine->line == 2 && secondLine->column == 1);

    const auto end = sources.getLocation(first, file->contents.size());
    assert(end && end->line == 4 && end->column == 1);
    assert(!sources.getLocation(first, file->contents.size() + 1));
    assert(!sources.getLocation(SourceFileId{}, 0));

    const auto text = sources.slice({first, 0, 9});
    assert(text && *text == "fn main()");
    assert(!sources.slice({first, 9, 2}));
    assert(!sources.slice({first, 0, file->contents.size() + 1}));

    const SourceFileId second = sources.addSource("empty.argon", "");
    assert(second.value == first.value + 1);
    assert(sources.getSource(second)->lineStarts.size() == 1);
    assert(sources.getLocation(second, 0)->line == 1);

    bool duplicateRejected = false;
    try {
        sources.addSource("main.argon", "different");
    } catch (const std::invalid_argument&) {
        duplicateRejected = true;
    }
    assert(duplicateRejected);

    bool emptyNameRejected = false;
    try {
        sources.addSource("", "");
    } catch (const std::invalid_argument&) {
        emptyNameRejected = true;
    }
    assert(emptyNameRejected);

    assert(SourceManager::run().state ==
           argonc::pipeline::StageState::Implemented);
}
