#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;
namespace codec = magicstar::packet_adapters::preview_ingress;
using codec::ChangedContainers;
using codec::InventoryPacket;
using codec::kFirstChangedContainer;
using codec::StackAction;
using codec::StackRequest;

void Require(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

void WriteChangedContainers(const ChangedContainers& containers, WireModel source) {
    constexpr std::array old{"ReservedContainerA", "ReservedContainerB", "ReservedContainerC", "ReservedContainerD"};
    constexpr std::array preview{"DiscPressBlockContainer", "DiscPressDyeContainer", "DiscPressDiscContainer",
                                 "DiscPressResultPreviewContainer", "VirtualContainer"};
    const char* separator = "";
    for (std::size_t index = 0; index < containers.size(); ++index) {
        if (!containers[index]) continue;
        const auto* name = source == WireModel::P2225 && index < old.size() ? old[index] : preview[index];
        std::cout << separator << "{\"container_id\":" << kFirstChangedContainer + index << ",\"name\":\"" << name << "\"}";
        separator = ",";
    }
}

void WriteItemName(std::string_view name) {
    std::cout << '"';
    for (const char& character : name) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20 || byte >= 0x7f || character == '"' || character == '\\') {
            std::cout << "\\u00" << Hex(std::string_view(&character, 1));
        } else {
            std::cout << character;
        }
    }
    std::cout << '"';
}

void WriteStackAction(const StackAction& action) {
    std::cout << "{\"wire_variant\":" << action.wire_variant << ",\"wire_selector\":" << +action.wire_selector
              << ",\"native_selector\":" << +action.native_selector << ",\"payload_hex\":\"" << Hex(action.payload)
              << '"';
    if (const auto& craft = action.grindstone) {
        std::cout << ",\"grindstone\":{\"recipe_network_id\":" << craft->recipe_network_id
                  << ",\"crafts\":" << +craft->crafts << ",\"repair_cost\":" << craft->repair_cost << '}';
    }
    if (!action.slots.empty()) {
        std::cout << ",\"slots\":[";
        const char* separator = "";
        for (const auto& slot : action.slots) {
            std::cout << separator << "{\"container_id\":" << +slot.container << ",\"dynamic_id\":";
            if (slot.dynamic_id) std::cout << *slot.dynamic_id;
            else std::cout << "null";
            std::cout << ",\"slot\":" << +slot.slot << ",\"stack_network_id\":" << slot.stack_id << '}';
            separator = ",";
        }
        std::cout << ']';
    }
    if (action.result_crafts) {
        std::cout << ",\"result_crafts\":" << +*action.result_crafts << ",\"results\":[";
        const char* separator = "";
        for (const auto& result : action.results) {
            std::cout << separator << "{\"descriptor_hex\":\"" << Hex(result.descriptor.wire_bytes)
                      << "\",\"count\":" << result.count << ",\"block_network_id\":" << result.block_network_id
                      << ",\"user_data_hex\":\"" << Hex(result.user_data) << '"';
            if (result.descriptor.metadata) {
                std::cout << ",\"name\":";
                WriteItemName(result.descriptor.name);
                std::cout << ",\"metadata\":" << *result.descriptor.metadata;
            }
            std::cout << '}';
            separator = ",";
        }
        std::cout << ']';
    }
    std::cout << '}';
}

void DescribeStackRequests(std::string_view version, const char* path) {
    const auto body = ReadBody(path, codec::kStackRequestBodyBudget, "inventory replay");
    std::vector<StackRequest> requests;
    const auto source = version == "2225" ? codec::StackRequestModel::P2225
                                           : codec::StackRequestModel::Legacy2168And2193;
    const auto check = codec::DescribeStackRequests(body, source, requests);
    if (!check) throw std::runtime_error(check.diagnostic);
    std::cout << "{\"packet_id\":147,\"wire_model\":\"" << version << "\",\"body_bytes\":" << body.size()
              << ",\"requests\":[";
    const char* request_separator = "";
    for (const auto& request : requests) {
        std::cout << request_separator << "{\"request_id\":" << request.id << ",\"actions\":[";
        const char* action_separator = "";
        for (const auto& action : request.actions) {
            std::cout << action_separator;
            WriteStackAction(action);
            action_separator = ",";
        }
        std::cout << "]}";
        request_separator = ",";
    }
    std::cout << "]}\n";
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_stack_request "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 147|144|30 BODY.bin\n"
                     "       replay_stack_request describe-2168|describe-2193|describe-2225 147 BODY.bin\n";
        return 2;
    }
    const std::string_view command = argv[1];
    const std::string_view id = argv[2];
    if (command == "describe-2168" || command == "describe-2193" || command == "describe-2225") {
        Require(id == "147", "description requires packet 147");
        DescribeStackRequests(command.substr(std::string_view("describe-").size()), argv[3]);
        return 0;
    }
    const auto operation = ReadOperation(command);
    Require(id == "144" || id == "147" || id == "30", "packet ID must be 144, 147 or 30");
    const auto packet = id == "144" ? InventoryPacket::PlayerAuthInput :
                        id == "147" ? InventoryPacket::StackRequest : InventoryPacket::Transaction;
    const auto body = ReadBody(argv[3], codec::InventoryBodyBudget(packet), "inventory replay");
    const auto source = ToWireModel(operation.source);
    codec::InventoryInputLayout inventory;
    std::string projected;
    const auto check = operation.target
        ? codec::ProjectInventoryInput(body, packet, source, ToWireModel(*operation.target), projected, inventory)
        : codec::InspectInventoryInput(body, packet, source, inventory);
    if (!check) throw std::runtime_error(check.diagnostic);
    const auto& requests = inventory.requests;

    std::cout << "{\"packet_id\":" << id << ",\"wire_model\":\"" << ModelName(operation.source)
              << "\",\"body_bytes\":" << body.size();
    if (id != "30") {
        const auto* action_18 = operation.source == WireModel::P2225 ? "\"CraftReservedAction\"" : "\"CraftDiscPress\"";
        std::cout << ",\"request_offset\":" << requests.request_offset
                  << ",\"request_bytes\":" << requests.request_bytes << ",\"request_count\":" << requests.request_count
                  << ",\"action_count\":" << requests.action_count << ",\"action_18\":"
                  << (requests.has_action_18 ? action_18 : "null") << ",\"changed_containers\":[";
        WriteChangedContainers(requests.changed_containers, operation.source);
        std::cout << ']';
    }
    if (const auto& transaction = inventory.transaction) {
        std::cout << ",\"transaction\":{\"offset\":" << transaction->offset
                  << ",\"bytes\":" << transaction->bytes << ",\"variant\":" << transaction->variant
                  << ",\"action_count\":" << transaction->action_count << ",\"changed_containers\":[";
        WriteChangedContainers(transaction->changed_containers, operation.source);
        std::cout << "]}";
    }
    if (operation.target) {
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    }
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Inventory replay failed: " << error.what() << '\n';
    return 1;
}
