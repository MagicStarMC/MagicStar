#pragma once

#include "MagicStar/Native/LegacyLogin.h"
#include "MagicStar/Native/ResidentHooks.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>

class BatchedNetworkPeer;
namespace magicstar::translation { class Session; }

namespace magicstar::host {

struct Connection {
    std::weak_ptr<BatchedNetworkPeer> peer;
    std::shared_ptr<translation::Session> session;
    std::mutex loginMutex;
    std::shared_ptr<native::VerifiedLogin> proof;
    enum class Loading { Waiting, Ready, Finished };
    std::atomic<Loading> legacyEnd{Loading::Waiting};

    Connection(const std::shared_ptr<BatchedNetworkPeer>& owner, std::shared_ptr<translation::Session> world)
        : peer(owner), session(std::move(world)) {}
};

std::shared_ptr<Connection> findConnection(BatchedNetworkPeer*);
bool installLogin(native::ResidentHooks&, const std::filesystem::path& directory);
bool prepareLogin(Connection&, std::string& frame);

} // namespace magicstar::host
