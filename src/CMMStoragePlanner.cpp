#include "argonc/cmm/CMM.hpp"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace argonc::cmm {
namespace {

std::size_t alignOffset(std::size_t value, std::size_t alignment) {
    alignment = std::max<std::size_t>(1, alignment);
    const std::size_t remainder = value % alignment;
    if (!remainder) return value;
    const std::size_t padding = alignment - remainder;
    if (value > std::numeric_limits<std::size_t>::max() - padding)
        return std::numeric_limits<std::size_t>::max();
    return value + padding;
}

void diagnostic(Plan& plan, const std::string& message, const mir::Function& function,
                mir::LocalId local = mir::InvalidLocal) {
    plan.diagnostics.push_back({message, function.name, mir::InvalidBlock, local});
}

} // namespace

void StoragePlanner::run(const mir::Module& module, Plan& plan) {
    plan.analysis.functions.clear();
    plan.analysis.functions.reserve(module.functions.size());
    OwnershipAnalysis::run(module, plan.analysis);
    LifetimeAnalysis::run(module, plan.analysis);
    EscapeAnalysis::run(module, plan.analysis);
    BorrowAnalysis::run(module, plan.analysis);
    InitializationAnalysis::run(module, plan.analysis);
    AggregateLayout::run(module, plan.analysis);

    for (std::size_t f = 0; f < module.functions.size() && f < plan.analysis.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = plan.analysis.functions[f];
        if (function.external) {
            for (auto& local : facts.locals) local.storage = StorageKind::Register;
            continue;
        }
        for (const auto& local : function.locals) {
            auto& item = facts.locals[static_cast<std::size_t>(local.id - 1)];
            const bool escapes = item.escape != EscapeKind::None;
            if ((local.storageAddress || item.ownership == OwnershipKind::Owned) && escapes) {
                item.storage = StorageKind::Heap;
            } else if (item.liveAcrossSuspend) {
                item.storage = StorageKind::AsyncFrame;
            } else if (local.storageAddress || item.ownership == OwnershipKind::Owned ||
                       item.ownership == OwnershipKind::Unknown) {
                item.storage = StorageKind::Stack;
            } else {
                item.storage = StorageKind::Register;
            }
            if (item.borrowedEscape && local.storageAddress && item.storage != StorageKind::Heap)
                diagnostic(plan, "borrowed stack storage escapes without heap promotion",
                           function, local.id);
        }
    }
}

void RegisterPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size() && f < plan.analysis.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = plan.analysis.functions[f];
        for (const auto& local : function.locals) {
            auto& item = facts.locals[static_cast<std::size_t>(local.id - 1)];
            if (!local.storageAddress && item.ownership == OwnershipKind::Trivial &&
                item.escape == EscapeKind::None && !item.liveAcrossSuspend)
                item.storage = StorageKind::Register;
        }
    }
}

void StackPlanner::run(const mir::Module& module, Plan& plan) {
    struct Slot {
        std::size_t offset{0};
        std::size_t size{0};
        std::size_t alignment{1};
        std::unordered_set<mir::BlockId> liveBlocks;
        bool reusable{false};
    };

    for (std::size_t f = 0; f < module.functions.size() && f < plan.analysis.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = plan.analysis.functions[f];
        std::vector<Slot> stackSlots;
        std::vector<Slot> asyncSlots;
        std::size_t stackOffset = 0;
        std::size_t asyncOffset = 0;

        auto allocate = [&](LocalFacts& item, mir::LocalId local,
                            std::vector<Slot>& slots, std::size_t& frameOffset) {
            item.offset = static_cast<std::size_t>(-1);
            // Reuse is deliberately block-conservative: two locals may share a
            // slot only when their proven live-block sets are both known and
            // disjoint. Empty facts are not evidence of non-overlap.
            if (!item.liveBlocks.empty()) {
                for (auto& slot : slots) {
                    const std::size_t requestedAlignment =
                        std::max<std::size_t>(1, item.alignment);
                    if (!slot.reusable || slot.size < item.size ||
                        slot.alignment % requestedAlignment != 0 ||
                        slot.offset % requestedAlignment != 0)
                        continue;
                    bool overlaps = false;
                    for (const auto block : item.liveBlocks) {
                        if (slot.liveBlocks.count(block)) {
                            overlaps = true;
                            break;
                        }
                    }
                    if (overlaps) continue;
                    slot.liveBlocks.insert(item.liveBlocks.begin(), item.liveBlocks.end());
                    item.offset = slot.offset;
                    return;
                }
            }

            const std::size_t alignment = std::max<std::size_t>(1, item.alignment);
            const std::size_t offset = alignOffset(frameOffset, alignment);
            if (offset == std::numeric_limits<std::size_t>::max() ||
                offset > std::numeric_limits<std::size_t>::max() - item.size) {
                diagnostic(plan, "stack frame size overflow", function, local);
                return;
            }
            item.offset = offset;
            frameOffset = offset + item.size;
            Slot slot;
            slot.offset = offset;
            slot.size = item.size;
            slot.alignment = alignment;
            slot.liveBlocks.insert(item.liveBlocks.begin(), item.liveBlocks.end());
            slot.reusable = !item.liveBlocks.empty();
            slots.push_back(std::move(slot));
        };

        for (const auto& local : function.locals) {
            if (!local.id || static_cast<std::size_t>(local.id) > facts.locals.size()) {
                diagnostic(plan, "stack planner received an invalid local identity",
                           function, local.id);
                continue;
            }
            auto& item = facts.locals[static_cast<std::size_t>(local.id - 1)];
            if (item.storage == StorageKind::Stack)
                allocate(item, local.id, stackSlots, stackOffset);
            else if (item.storage == StorageKind::AsyncFrame)
                allocate(item, local.id, asyncSlots, asyncOffset);
            else
                item.offset = static_cast<std::size_t>(-1);
        }
        facts.stackSize = alignOffset(stackOffset, 8);
        facts.asyncFrameSize = alignOffset(asyncOffset, 8);
    }
}

void StaticStoragePlanner::run(const mir::Module& module, Plan& plan) {
    // Static-duration values are represented by module storage, not function locals.
    // The current MIR has no static-local declaration kind, so accepting one here
    // would require inventing lifetime semantics.
    for (std::size_t f = 0; f < module.functions.size() && f < plan.analysis.functions.size(); ++f) {
        const auto& function = module.functions[f];
        for (const auto& local : function.locals) {
            const auto& facts = plan.analysis.functions[f].locals[static_cast<std::size_t>(local.id - 1)];
            if (facts.storage == StorageKind::Static)
                diagnostic(plan, "function-local MIR value cannot use static storage", function, local.id);
        }
    }
}

void AsyncStoragePlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size() && f < plan.analysis.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = plan.analysis.functions[f];
        for (const auto& local : function.locals) {
            auto& item = facts.locals[static_cast<std::size_t>(local.id - 1)];
            if (item.liveAcrossSuspend && item.escape != EscapeKind::Return)
                item.storage = StorageKind::AsyncFrame;
            if (item.liveAcrossSuspend && !function.isAsync)
                diagnostic(plan, "non-async function has a local live across suspension",
                           function, local.id);
        }
    }
    StackPlanner::run(module, plan);
}

void ABIStoragePlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size() && f < plan.analysis.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = plan.analysis.functions[f];
        for (mir::LocalId argument : function.arguments) {
            if (!argument || static_cast<std::size_t>(argument) > facts.locals.size()) {
                diagnostic(plan, "ABI argument references an invalid MIR local", function, argument);
                continue;
            }
            const auto& item = facts.locals[static_cast<std::size_t>(argument - 1)];
            if (!item.alignment || (item.alignment & (item.alignment - 1)) != 0)
                diagnostic(plan, "ABI argument alignment is not a power of two", function, argument);
        }
    }
}

} // namespace argonc::cmm
