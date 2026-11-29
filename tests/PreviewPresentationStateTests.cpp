#include "MagicStar/PacketAdapters/Preview/PreviewBoundedCollections.h"
#include "MagicStar/PacketAdapters/Preview/PreviewChatAttributes.h"
#include "MagicStar/PacketAdapters/Preview/PreviewDataStore.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace packet_adapters::preview_wire;
using namespace std::string_literals;
namespace collections = packet_adapters::preview_collections;
namespace data_store = packet_adapters::preview_data_store;
namespace presentation = packet_adapters::preview_presentation;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkCollections() {
    auto fog = "\x10"s;
    for (unsigned index = 0; index < 8; ++index) fog += "\1x\1y";
    auto output = fog;
    std::uint32_t fogCount = 0;
    require(collections::ProjectFog(output, WireModel::P2225, WireModel::P2259, output, fogCount) &&
                output == fog && fogCount == 16,
            "maximum shared fog stack preserves duplicate entries and order when aliasing");
    auto largeFog = fog + "\1z";
    largeFog.front() = '\x11';
    require(collections::InspectFog(largeFog, WireModel::P2225, fogCount) && fogCount == 17 &&
                collections::ProjectFog(largeFog, WireModel::P2225, WireModel::P2259, output, fogCount)
                    .disposition == BodyDisposition::CapacityExceeded &&
                collections::ProjectFog(largeFog, WireModel::P2259, WireModel::P2225, output, fogCount)
                    .disposition == BodyDisposition::CapacityExceeded,
            "the same preview limit applies to both projection directions");
    largeFog.pop_back();
    require(collections::ProjectFog(largeFog, WireModel::P2225, WireModel::P2259, output, fogCount)
                    .disposition == BodyDisposition::InvalidBody && output == fog && fogCount == 17,
            "validate every fog entry before applying the target count limit");

    const auto emotes = "\x2a\6"s + std::string(6 * 16, '\0');
    P2225EmoteList emoteLayout{};
    require(collections::ProjectEmotes(emotes, WireModel::P2225, WireModel::P2259, output, emoteLayout) &&
                output == emotes && emoteLayout.runtime_id == 42 && emoteLayout.emote_count == 6,
            "preserve the emote owner's runtime ID and each UUID");

    const auto diagnostics = std::string(36, '\0') + '\x70' + std::string(112 * 9, '\0') +
                             "\0\0\0\x22"s + std::string(34 * 26, '\0');
    P2225DiagnosticsCounts counts{1, 2};
    const auto fixed = collections::InspectDiagnostics(diagnostics, WireModel::P2225, counts);
    const auto projected = collections::ProjectDiagnostics(diagnostics, WireModel::P2225,
                                                           WireModel::P2259, output, counts);
    require(fixed.disposition == BodyDisposition::CapacityExceeded &&
                std::string_view(fixed.diagnostic).find("Whisker") != std::string_view::npos &&
                projected.disposition == BodyDisposition::CapacityExceeded &&
                std::string_view(projected.diagnostic).find("memory categories") != std::string_view::npos &&
                output == emotes && counts.memory_categories == 1 && counts.whisker_scopes == 2,
            "keep the fixed scope limit and the preview memory-limit precedence");
}

void checkDataStore() {
    const auto fixed = "\1s\1p\0\1\1\4\0\0\0\5\0\0\0"s;
    const auto preview = "\1v\2\3yay\7\0\0\0"s;
    data_store::UpdateLayout update;
    require(static_cast<bool>(data_store::InspectUpdate(fixed, WireModel::P2225, update)),
            "inspect the complete fixed update body");
    const auto fixedLayout = std::get<data_store::FixedUpdateLayout>(update);
    require(fixedLayout.store_name_bytes == 1 && fixedLayout.path_bytes == 0 &&
                fixedLayout.property_count == 4 && fixedLayout.path_count == 5,
            "fixed property and path counters remain distinct");
    require(data_store::InspectUpdate(preview, WireModel::P2259, update) &&
                std::get<data_store::PreviewUpdateLayout>(update).count == 7 &&
                data_store::CheckUpdateProjection(preview, WireModel::P2259).disposition ==
                    BodyDisposition::CannotRepresent &&
                data_store::CheckUpdateProjection(preview.substr(0, preview.size() - 1), WireModel::P2259)
                    .disposition == BodyDisposition::InvalidBody,
            "validate the preview counter before returning the projection refusal");

    auto output = "\0"s;
    data_store::BatchLayout batch;
    require(data_store::ProjectBatch(output, WireModel::P2225, output, batch) &&
                output == "\0"s && batch.actions == 0,
            "round-trip the shared empty batch in aliased storage");
    const auto removal = "\1\2\1v"s;
    require(data_store::InspectBatch(removal, WireModel::P2259, batch) && batch.removals == 1 &&
                data_store::ProjectBatch(removal, WireModel::P2259, output, batch).disposition ==
                    BodyDisposition::CannotRepresent &&
                data_store::ProjectBatch(removal + '\0', WireModel::P2259, output, batch).disposition ==
                    BodyDisposition::InvalidBody && output == "\0"s && batch.removals == 1,
            "validate each batch end and preserve results when identities cannot be projected");
}

void checkTextAndAttributes() {
    const auto prefix = "\0\2\2\1m\2\1a\1b"s;
    const auto suffix = "\1x\1p\1\1f"s;
    const auto text = prefix + suffix;
    auto output = text;
    presentation::TextSummary summary{};
    require(presentation::ProjectText(output, WireModel::P2225, WireModel::P2259, output, summary) &&
                output == prefix + '\0' + suffix && summary.queue_offset == prefix.size() && !summary.queued,
            "insert the queue flag before the XUID and keep the filtered suffix");
    require(presentation::ProjectText(output, WireModel::P2259, WireModel::P2225, output, summary) &&
                output == text,
            "remove only the disabled queue flag in the fixed layout");
    const auto queued = prefix + '\1' + suffix;
    require(presentation::InspectText(queued, WireModel::P2259, summary) && summary.queued &&
                presentation::ProjectText(queued, WireModel::P2259, WireModel::P2225, output, summary)
                    .disposition == BodyDisposition::CannotRepresent &&
                presentation::ProjectText(queued.substr(0, queued.size() - 1), WireModel::P2259,
                                          WireModel::P2225, output, summary).disposition ==
                    BodyDisposition::InvalidBody && output == text && summary.queued,
            "validate the whole body before refusing queued Text");

    const auto layer = "\2\1L\0\1\1a\0"s;
    const auto shared = layer + "\0\1\10override"s;
    const auto stringOperand = layer + "\3\1x\10override"s;
    presentation::AttributeLayerSummary attributes;
    require(presentation::ProjectAttributeLayer(shared, WireModel::P2225, WireModel::P2259, output, attributes) &&
                output == shared && attributes.kind == 2 && attributes.string_operands == 0,
            "project the unchanged layer and canonical boolean operand");
    require(presentation::InspectAttributeLayer(stringOperand, WireModel::P2259, attributes) &&
                attributes.string_operands == 1 &&
                presentation::ProjectAttributeLayer(stringOperand, WireModel::P2259, WireModel::P2225,
                                                    output, attributes).disposition ==
                    BodyDisposition::CannotRepresent && output == shared && attributes.string_operands == 1,
            "expose the preview operand while guarding the fixed model");
    attributes = {3, 0};
    const auto malformed = presentation::ProjectAttributeLayer(stringOperand + '\0', WireModel::P2259,
                                                               WireModel::P2225, output, attributes);
    require(malformed.disposition == BodyDisposition::InvalidBody && malformed.diagnostic &&
                std::string_view(malformed.diagnostic) == "invalid attribute layer body end" &&
                output == shared && attributes.kind == 3 && attributes.string_operands == 0,
            "reject a trailing byte before projecting preview-only operands and preserve caller results");
}

} // namespace

void runPreviewPresentationStateTests() {
    checkCollections();
    checkDataStore();
    checkTextAndAttributes();
}

} // namespace magicstar::tests
