#include "MagicStar/Translation/Session.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/Translation/ResourcePacks.h"
#include "MagicStar/Translation/Roster.h"
#include "MagicStar/Translation/Movement.h"
#include "MagicStar/Translation/Actors.h"
#include "MagicStar/Translation/Effects.h"
#include "MagicStar/Translation/Trade.h"
#include "MagicStar/Translation/Transaction.h"
#include "MagicStar/Translation/StackResponse.h"
#include "MagicStar/Translation/StackRequest.h"

namespace magicstar::translation {

using namespace packet_adapters;

Action Session::receive(std::string& bytes) {
    const auto frame = Frame::primary(bytes);
    std::scoped_lock lock(mutex);
    if (!frame || !route.known() || phase == Phase::Failed) return Action::Malformed;
    if (frame->id == 193 || frame->id == 94) return Action::Unsupported;
    if (frame->id == 1) {
        if (phase != Phase::Login) return Action::Malformed;
        const auto prefix = InspectLoginPrefix(bytes, route.client);
        if (prefix.status != LoginFrameStatus::Ready) return Action::Malformed;
        SharedWriteLoginProtocolVersion(bytes, prefix, route.host);
        phase = Phase::Joining;
        return Action::Replace;
    }
    if (phase == Phase::Settings || phase == Phase::Login) return Action::Malformed;
    if (frame->id == 8) return packResponse(route, bytes);
    if (frame->id == 129 || frame->id == 135 || frame->id == 175) return chunkRequest(route, bytes);
    if (frame->id == 144 || frame->id == 147) {
        if (phase != Phase::Playing || !items) return Action::Malformed;
        std::vector<std::uint32_t> ids;
        const StackScope scope{{*items, blocks, PacketDirection::ClientToServer},
                               window, recipes.get(), creative.get(), ids};
        std::string request;
        Action status;
        if (frame->id == 144) status = movement(route, bytes, scope);
        else {
            if (bytes.size() > 65536) return Action::Malformed;
            status = StackRequest(route, frame->body, scope).translate(request);
        }
        if (ids.empty()) return status;
        if (status == Action::Unsupported) return rejectRequests(route.client, ids, bytes);
        if ((status == Action::Replace || status == Action::Pass) && !requests.submit(ids, window.id))
            return Action::Omit;
        if (frame->id == 147 && status == Action::Replace) bytes = Frame::encode(147, request);
        return status;
    }
    if (frame->id == 30 || frame->id == 31) {
        if (phase != Phase::Playing || !items) return Action::Malformed;
        const Exchange incoming{*items, blocks, PacketDirection::ClientToServer};
        const auto protocols = route.direction(incoming.direction);
        auto delivery = frame->id == 30 ? transaction(protocols, *frame, incoming)
            : inventory(protocols, *frame, incoming, player, window);
        if (delivery.action == Action::Replace) bytes.swap(delivery.bytes);
        return delivery.action;
    }
    if (frame->id == 123) {
        if (phase != Phase::Playing) return Action::Malformed;
        auto sound = levelSound(route, *frame, PacketDirection::ClientToServer, blocks);
        if (sound.action == Action::Replace) bytes.swap(sound.bytes);
        return sound.action;
    }
    if (frame->id == 44) {
        if (phase != Phase::Playing) return Action::Malformed;
        auto swing = animation({route.client, route.host}, *frame, player);
        if (swing.action == Action::Replace) bytes.swap(swing.bytes);
        return swing.action;
    }
    if (frame->id == 47) {
        if (frame->body.size() != 3 || static_cast<unsigned char>(frame->body[2]) > 1) return Action::Malformed;
        // A stale client close must not close a later window.
        const auto id = static_cast<std::uint8_t>(frame->body[0]);
        if (id && id <= 100 && window.id && window.id != id) return Action::Omit;
    }
    return Action::Pass;
}

Publication Session::prepare(Frame frame) {
    std::scoped_lock lock(mutex);
    if (frame.id == 5) return {{Action::Pass}};
    if (!route.known() || phase == Phase::Failed) return {{Action::Malformed}};
    if (frame.id == 143) {
        if (phase != Phase::Settings || frame.body.size() != 10) return {{Action::Malformed}};
        if (route.client == 2259) {
            std::string network(frame.body);
            network.push_back('\0');
            return {Delivery::replace(frame.id, network)};
        }
        return {{Action::Pass}};
    }
    if (phase == Phase::Settings || phase == Phase::Login) return {{Action::Malformed}};
    if (frame.id == 6) return {packInfo(route, frame.body)};
    if (frame.id == 7) return {packStack(route, frame.body)};
    if (frame.id == 63) {
        Publication result{{Action::Malformed}};
        result.packet = roster(route, frame.body, result.before);
        return result;
    }
    if (frame.id == 11) {
        if (phase != Phase::Joining || !deferredWorld.empty() || frame.body.empty() ||
            frame.body.size() > kStartGameBodyBudget) return {{Action::Malformed}};
        if (P121EmbedsItemRegistry(route.client)) {
            // Old clients require #162 inside #11. Keep #165 in its original
            // position and never publish a world with an unverified item table.
            deferredWorld.assign(frame.body);
            return {{Action::Omit}};
        }
        Publication result{{Action::Malformed}};
        result.packet = startGame(route, frame.body, {}, definitions, result.player);
        return result;
    }
    if (frame.id == 162) {
        const auto embedded = P121EmbedsItemRegistry(route.client);
        if (items || (embedded ? deferredWorld.empty() : phase != Phase::World)) return {{Action::Malformed}};
        auto registry = ItemTable::prepare(route, frame.body, digest);
        if (!registry.binding) return {{Action::Unsupported}};
        Publication result{{Action::Malformed}};
        result.items = std::move(registry.binding);
        if (!embedded) {
            result.packet = Delivery::replace(162, registry.body);
            return result;
        }
        result.packet = startGame(route, deferredWorld, registry.body, definitions, result.player);
        if (result.packet.action != Action::Replace) return result;
        if (!actorProperties.empty()) {
            result.before.push_back(std::move(result.packet.bytes));
            for (std::size_t i = 1; i < actorProperties.size(); ++i)
                result.before.push_back(std::move(actorProperties[i - 1]));
            result.packet.bytes = std::move(actorProperties.back());
        }
        return result;
    }
    if (!deferredWorld.empty()) {
        if (frame.id != 165 || actorProperties.size() >= 64 || frame.body.size() > 65536 - deferredBytes)
            return {{Action::Unsupported}};
        deferredBytes += frame.body.size();
        actorProperties.push_back(Frame::encode(frame.id, frame.body));
        return {{Action::Omit}};
    }
    if (frame.id == 344) return {bootstrap(route, frame, items.get())};
    if (IsUnavailableEarlyP121Packet(route.client, frame.id) ||
        (route.client < 924 && frame.id >= 337 && frame.id <= 343)) return {{Action::Omit}};
    switch (frame.id) {
    case 123: return {levelSound(route, frame, PacketDirection::ServerToClient, blocks)};
    case 25: case 27: case 86: case 87: case 142:
        if (!items) return {{Action::Malformed}};
        return {effect(route, frame, {*items, blocks, PacketDirection::ServerToClient})};
    case 26: case 36: case 43: case 56: case 72: case 76: case 119:
    case 122: case 198: case 302: case 303: case 337:
        return {bootstrap(route, frame, items.get())};
    case 44: return {animation({route.host, route.client}, frame, player)};
    case 316: case 320: {
        if (!items) return {{Action::Malformed}};
        Publication result{{Action::Malformed}};
        result.packet = aimPresets(route, frame, *items, aim.get(), result.aim);
        return result;
    }
    }
    if (frame.id == 145 || frame.id == 52) {
        if (!items) return {{Action::Malformed}};
        auto catalog = catalogs(route, frame, {*items, blocks, PacketDirection::ServerToClient}, recipes.get());
        Publication result{std::move(catalog.packet)};
        result.directory = std::move(catalog.directory);
        return result;
    }
    if (frame.id == 199) return {unlocks(frame.body, recipes.get())};
    if (frame.id == 12 || frame.id == 13 || frame.id == 15 || frame.id == 39) {
        if (!items) return {{Action::Malformed}};
        return {actor(route, frame, {*items, blocks, PacketDirection::ServerToClient})};
    }
    if (frame.id == 111) return {actorDelta(route, frame.body)};
    if (frame.id == 58 || frame.id == 174 || frame.id == 172 || frame.id == 21 || frame.id == 110)
        return {terrain(route, frame, blocks, cache)};
    if (frame.id == 41 || frame.id == 29 || frame.id == 187) return {playerAttributes(route, frame)};
    if (frame.id == 46 || frame.id == 80 || frame.id == 81 || frame.id == 47) {
        if (!items || frame.body.size() < 2) return {{Action::Malformed}};
        const auto id = static_cast<std::uint8_t>(frame.body[0]);
        if (frame.id == 47) {
            if (frame.body.size() != 3 || static_cast<unsigned char>(frame.body[2]) > 1) return {{Action::Malformed}};
            Publication result{{Action::Pass}};
            if (id == window.id) result.window = Window{};
            return result;
        }
        Publication result{{Action::Pass}};
        if (frame.id == 46) result.packet = bootstrap(route, frame, items.get());
        result.window = Window{id, static_cast<std::uint8_t>(frame.body[1])};
        if (frame.id == 80) result.packet = offers(route, frame.body, *items, blocks, *result.window);
        if (frame.id == 81 && !ValidateLegacyUpdateEquip(frame.body, *items)) return {{Action::Unsupported}};
        return result;
    }
    if (frame.id == 30 || frame.id == 31 || frame.id == 32 || frame.id == 49 || frame.id == 50) {
        if (!items) return {{Action::Malformed}};
        const Exchange outgoing{*items, blocks, PacketDirection::ServerToClient};
        const auto protocols = route.direction(outgoing.direction);
        if (frame.id == 30) return {transaction(protocols, frame, outgoing)};
        Publication result{{Action::Pass}};
        auto next = window;
        result.packet = inventory(protocols, frame, outgoing, player, next);
        if (frame.id == 49) result.window = next;
        return result;
    }
    if (frame.id == 148) {
        std::string output;
        Publication response{{Action::Malformed}};
        const auto result = TranslateStackResponse(route.host, route.client, frame.body, output, &response.acknowledged);
        if (result == P2225InventoryConversionStatus::Converted) {
            if (!requests.matches(response.acknowledged)) return {{Action::Omit}};
            response.packet = Delivery::replace(frame.id, output);
            return response;
        }
        return {{result == P2225InventoryConversionStatus::Unsupported ? Action::Unsupported : Action::Malformed}};
    }
    return {{Action::Pass}};
}

void Session::sent(std::uint32_t id, Publication& publication) {
    std::scoped_lock lock(mutex);
    if (phase == Phase::Failed) return;
    if (id == 143) phase = Phase::Login;
    if (publication.player) player = publication.player;
    if (publication.window) {
        if (id == 47 || id == 46 || id == 81 || window.id != publication.window->id) requests.close(window.id);
        window = std::move(*publication.window);
    }
    if (id == 148) requests.sent(publication.acknowledged);
    if (publication.aim) aim = std::move(publication.aim);
    if (publication.directory) {
        if (id == 52) recipes = std::move(publication.directory);
        else if (id == 145) creative = std::move(publication.directory);
    }
    if (id == 11) phase = Phase::World;
    if (publication.items) {
        items = std::move(publication.items);
        deferredWorld.clear();
        actorProperties.clear();
        phase = Phase::Playing;
    }
}

bool Session::fail() {
    std::scoped_lock lock(mutex);
    if (phase == Phase::Failed) return false;
    phase = Phase::Failed;
    items.reset();
    recipes.reset();
    creative.reset();
    aim.reset();
    actorProperties.clear();
    deferredWorld.clear();
    return true;
}
} // namespace magicstar::translation
