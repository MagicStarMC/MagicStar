#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace magicstar::packet_adapters {

using ProtocolId = std::int32_t;
using PacketId = std::uint32_t;

enum class PacketDirection : std::uint8_t {
    ClientToServer,
    ServerToClient,
};

enum class ConversionResult : std::uint8_t {
    Exact,
    Lossy,
    Drop,
    Unsupported,
};

enum class PacketCriticality : std::uint8_t {
    Critical,
    NonCritical,
};

struct ProtocolPair {
    ProtocolId source;
    ProtocolId target;

    constexpr bool operator==(ProtocolPair const&) const = default;
};

struct AdapterKey {
    PacketDirection direction;
    ProtocolPair protocols;
    PacketId sourcePacketId;

    constexpr bool operator==(AdapterKey const&) const = default;
};

struct AdapterContract {
    AdapterKey key;
    ConversionResult result;
    PacketCriticality criticality;

    constexpr bool operator==(AdapterContract const&) const = default;
};

class AdapterRegistry {
public:
    template <std::size_t Size>
    consteval explicit AdapterRegistry(std::array<AdapterContract, Size> const& contracts) noexcept
    : contracts_(contracts), valid_(validate(contracts_)) {}

    template <std::size_t Size>
    AdapterRegistry(std::array<AdapterContract, Size>&&) = delete;

    template <std::size_t Size>
    AdapterRegistry(std::array<AdapterContract, Size> const&&) = delete;

    [[nodiscard]] constexpr bool valid() const noexcept { return valid_; }

    [[nodiscard]] constexpr ConversionResult resolve(AdapterKey const& key) const noexcept {
        if (!valid_ || !validKey(key)) {
            return ConversionResult::Unsupported;
        }

        for (auto const& contract : contracts_) {
            if (contract.key == key) {
                return contract.result;
            }
        }
        return ConversionResult::Unsupported;
    }

    // Keep the pair policy reusable by evidence-only contracts without exposing mutable registry state.
    [[nodiscard]] static constexpr bool isValidDirection(PacketDirection direction) noexcept {
        return validDirection(direction);
    }

    [[nodiscard]] static constexpr bool isValidResult(ConversionResult result) noexcept {
        return validResult(result);
    }

    [[nodiscard]] static constexpr bool isValidCriticality(PacketCriticality criticality) noexcept {
        return validCriticality(criticality);
    }

    [[nodiscard]] static constexpr bool isValidPair(
        PacketDirection direction,
        ProtocolPair const& protocols
    ) noexcept {
        return validPair(direction, protocols);
    }

    [[nodiscard]] static constexpr bool isValidKey(AdapterKey const& key) noexcept {
        return validKey(key);
    }

private:
    [[nodiscard]] static constexpr bool validDirection(PacketDirection direction) noexcept {
        switch (direction) {
        case PacketDirection::ClientToServer:
        case PacketDirection::ServerToClient:
            return true;
        }
        return false;
    }

    [[nodiscard]] static constexpr bool validResult(ConversionResult result) noexcept {
        switch (result) {
        case ConversionResult::Exact:
        case ConversionResult::Lossy:
        case ConversionResult::Drop:
        case ConversionResult::Unsupported:
            return true;
        }
        return false;
    }

    [[nodiscard]] static constexpr bool validCriticality(PacketCriticality criticality) noexcept {
        switch (criticality) {
        case PacketCriticality::Critical:
        case PacketCriticality::NonCritical:
            return true;
        }
        return false;
    }

    [[nodiscard]] static constexpr bool validPair(
        PacketDirection direction,
        ProtocolPair const& protocols
    ) noexcept {
        if (direction == PacketDirection::ClientToServer) {
            return (protocols.source == 944 || protocols.source == 1001) && protocols.target == 975;
        }
        if (direction == PacketDirection::ServerToClient) {
            return protocols.source == 975 && (protocols.target == 944 || protocols.target == 1001);
        }
        return false;
    }

    [[nodiscard]] static constexpr bool validKey(AdapterKey const& key) noexcept {
        return validDirection(key.direction) && validPair(key.direction, key.protocols)
            && key.sourcePacketId != 0;
    }

    [[nodiscard]] static constexpr bool validate(std::span<AdapterContract const> contracts) noexcept {
        for (std::size_t index = 0; index < contracts.size(); ++index) {
            auto const& contract = contracts[index];
            if (!validKey(contract.key) || !validResult(contract.result)
                || !validCriticality(contract.criticality)) {
                return false;
            }
            if (contract.criticality == PacketCriticality::Critical
                && (contract.result == ConversionResult::Lossy || contract.result == ConversionResult::Drop)) {
                return false;
            }
            for (std::size_t previous = 0; previous < index; ++previous) {
                if (contracts[previous].key == contract.key) {
                    return false;
                }
            }
        }
        return true;
    }

    std::span<AdapterContract const> const contracts_;
    bool const valid_;
};

inline constexpr std::array<AdapterContract, 0> kAdapterContracts{};
inline constexpr AdapterRegistry kAdapterRegistry{kAdapterContracts};

} // namespace magicstar::packet_adapters
