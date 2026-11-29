# Changelog

All notable changes to MagicStar are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [0.1.0] - 2026-11-29

### Added

- Windows x64 server release for LeviLamina `26.60.9` and Bedrock Dedicated Server `1.26.60.6`.
- Single-port compatibility for Bedrock 1.26.00, 1.26.10, 1.26.20/1.26.21, 1.26.30, 1.26.40 and 1.26.50/1.26.51 clients, alongside the native 1.26.60 protocol.
- The standard build enables each legacy protocol once its startup checks pass. Install with `lip install github.com/MagicStarMC/MagicStar`.

### Fixed

- Legacy item use and release now accept valid air-click placeholders and preserve native world checks for actual block interactions. Added consumption feedback, command catalogue fixes and improvements to entity, inventory and world synchronization.

### Compatibility

- BDS still performs Xbox authentication, permissions and gameplay decisions. The plugin verifies the pinned server image and ABI before enabling adapters.
- The release targets vanilla worlds. Custom registries, Editor/Education worlds and preview protocols are outside its support scope. Some target clients omit events or presentation features they cannot represent.
- MagicStar is MIT licensed. See the [license](https://github.com/MagicStarMC/MagicStar/blob/v0.1.0/LICENSE) and [third-party notices](https://github.com/MagicStarMC/MagicStar/blob/v0.1.0/THIRD_PARTY_NOTICES.md).
