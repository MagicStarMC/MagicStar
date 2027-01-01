// Compiled only into a separately versioned, non-distributable probe host.
// Never change BDS authentication settings or accept credentials here.
inline std::optional<NetherNetBinding> netherNetBinding(std::istream& properties) {
    const char* enabled = std::getenv("MAGICSTAR_ISOLATED_FIXTURE");
    if (!enabled || std::string_view(enabled) != "loopback" || std::getenv("MAGICSTAR_RAKNET_IPV4")) return {};
    std::string line, udp;
    NetherNetBinding binding;
    unsigned seen{};
    while (std::getline(properties, line)) {
        if (line.empty() || line.front() == '#') continue;
        const auto split = line.find('=');
        if (!split || split == line.npos || line.find_first_of(" \t:") < split) return {};
        const auto key = line.substr(0, split);
        const auto value = line.substr(split + 1);
        unsigned bit{};
        if (key == "server-name") {
            binding.name = value;
            continue;
        }
        if (key == "server-ip") bit = value == "127.0.0.1" ? 1 : 0;
        else if (key == "transport") bit = value == "nethernet" ? 2 : 0;
        else if (key == "allow-list") bit = value == "false" ? 4 : 0;
        else if (key == "online-mode") bit = value == "false" ? 8 : 0;
        else if (key == "enable-lan-visibility") bit = value == "false" ? 16 : 0;
        else if (key == "max-players") bit = (value == "2" || value == "8" || value == "32") ? 32 : 0;
        else if (key == "level-name") {
            if (!value.starts_with("mslab-") || value.size() > 54 || value.size() == 6 ||
                value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") != value.npos) return {};
            bit = 64;
        } else if (key == "server-port" || key == "server-portv6") {
            auto& port = key == "server-port" ? binding.port : binding.portV6;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), port);
            if (parsed.ec != std::errc{} || std::to_string(port) != value || port < 1025 || port > 65525) return {};
            bit = key == "server-port" ? 128 : 256;
        } else if (key == "server-udp-ports") {
            udp = value;
            bit = 512;
        } else continue;
        if (!bit || (seen & bit)) return {};
        seen |= bit;
    }
    const auto rtc = std::to_string(binding.port + 10);
    if (!properties.eof() || properties.bad() || seen != 1023 || binding.portV6 != binding.port + 1 ||
        udp != "127.0.0.1:" + rtc + ":" + rtc) return {};
    binding.explicitLoopback = true;
    return binding;
}
