#include "MagicStar/PacketAdapters/P120/P622ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P622WorldDirectories.h"
#include "MagicStar/PacketAdapters/P120/P630ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P649ActorDirectory.h"
#include "MagicStar/PacketAdapters/P120/P649BiomeDefinitions.h"
#include "MagicStar/PacketAdapters/P120/P649ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P662ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P671BiomeDefinitions.h"
#include "MagicStar/PacketAdapters/P120/P671ItemComponents.h"
#include <fstream>
#include <stdexcept>

using namespace magicstar::packet_adapters;

void save(std::string name, std::string_view data)
{
    std::ofstream file(name, std::ios::binary);
    if (data.empty() || !file.write(data.data(), data.size()))
        throw std::runtime_error(name);
}

int main()
{
    std::string components;
    const auto items622 = BuildP622BdsReferenceEmbeddedItemRegistry();
    if (!BuildP622BdsReferenceItemComponents(items622, components))
        return 1;
    save("622.items", items622);
    save("622.components", components);
    save("622.actors", P622ActorDirectoryBody());
    save("622.biomes", P622BiomeDefinitionBody());
    const auto items630 = BuildP630BdsReferenceEmbeddedItemRegistry();
    if (!BuildP630BdsReferenceItemComponents(items630, components))
        return 1;
    save("630.items", items630);
    save("630.components", components);
    save("630.actors", P630ActorDirectoryBody());
    save("630.biomes", P630BiomeDefinitionBody());
    const auto items649 = BuildP649BdsReferenceEmbeddedItemRegistry();
    if (!BuildP649BdsReferenceItemComponents(items649, components))
        return 1;
    save("649.items", items649);
    save("649.components", components);
    save("649.actors", P649ActorDirectoryBody());
    save("649.biomes", P649BiomeDefinitionBody());
    const auto items662 = BuildP662BdsReferenceEmbeddedItemRegistry();
    if (!BuildP662BdsReferenceItemComponents(items662, components))
        return 1;
    save("662.items", items662);
    save("662.components", components);
    save("662.actors", P662ActorDirectoryBody());
    save("662.biomes", P671BiomeDefinitionBody());
    const auto items671 = BuildP671BdsReferenceEmbeddedItemRegistry();
    if (!BuildP671BdsReferenceItemComponents(items671, components))
        return 1;
    save("671.items", items671);
    save("671.components", components);
    save("671.actors", P671ActorDirectoryBody());
    save("671.biomes", P671BiomeDefinitionBody());
}
