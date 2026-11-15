#pragma once

#include "MagicStar/PacketAdapters/P2225CreativeContent.h"

namespace magicstar::packet_adapters {

struct P2225CraftingDataDiagnostics {
    std::uint32_t sourceRecipeCount = 0;
    std::uint32_t retainedRecipeCount = 0;
    std::uint32_t filteredAbsentUnlockCount = 0;
    std::uint32_t filteredUnavailableCount = 0;
};

namespace detail {
class P2225CraftingRecipeReader {
public:
    P2225CraftingRecipeReader(P2225InventoryCursor& cursor, P2225InventoryWriter& writer)
    : mCursor(cursor), mWriter(writer) {}

    void string() { auto start = mCursor.offset(); (void)mCursor.slice(); mWriter.append(mCursor.since(start)); }
    void varint() { auto start = mCursor.offset(); (void)mCursor.var32(); mWriter.append(mCursor.since(start)); }
    void boolean() { auto start = mCursor.offset(); (void)mCursor.boolean(); mWriter.append(mCursor.since(start)); }

    bool ingredient() {
        auto variant = mCursor.var32();
        if (!mCursor.valid()) { return false; }
        if (variant == 0) {
            if (mCursor.signed32() != 32767) { unsupported = true; }
            mWriter.zero();
        } else if (variant == 1) {
            auto type = mCursor.slice();
            if (!mCursor.valid()) { return false; }
            if (type == "name") {
                // Deferred descriptors preserve names without guessing a numeric item registry.
                mWriter.append(std::string_view("\4", 1));
                string();
                auto metadata = mCursor.signed32();
                if (metadata < -32768 || metadata > 32767) { unsupported = true; }
                auto bits = static_cast<std::uint16_t>(metadata);
                char encoded[]{static_cast<char>(bits), static_cast<char>(bits >> 8)};
                mWriter.append(std::string_view(encoded, 2));
            } else if (type == "molang") {
                mWriter.append(std::string_view("\2", 1));
                string();
                auto version = mCursor.take(2);
                if (!mCursor.valid()) { return false; }
                if (static_cast<std::uint8_t>(version[1]) != 0) { unsupported = true; }
                mWriter.append(version.substr(0, 1));
            } else if (type == "item_tag") {
                mWriter.append(std::string_view("\3", 1));
                string();
                if (mCursor.signed32() != 32767) { unsupported = true; }
            } else {
                unknownGrammar = true;
                return false;
            }
        } else {
            unknownGrammar = true;
            return false;
        }
        auto start = mCursor.offset();
        auto count = mCursor.signed32();
        if (!mCursor.valid() || count < 0) { return false; }
        mWriter.append(mCursor.since(start));
        return true;
    }

    bool ingredients(std::uint32_t count) {
        if (!mCursor.countFits(count, 3)) { return false; }
        for (std::uint32_t index = 0; index < count; ++index) {
            if (!ingredient()) { return false; }
        }
        return true;
    }

    bool ingredientList() {
        auto count = mCursor.var32();
        mWriter.var32(count);
        return ingredients(count);
    }

    bool item() {
        auto item = parseP2225CreativeItem(mCursor);
        switch (item.status) {
        case P2225CreativeItemStatus::Malformed: return false;
        case P2225CreativeItemStatus::KnownUnavailable: unavailable = true; break;
        case P2225CreativeItemStatus::UnknownSource: unsupported = true; break;
        case P2225CreativeItemStatus::Representable: writeP1001CreativeItem(mWriter, item); break;
        }
        return true;
    }

    bool recipe(std::uint32_t tag) {
        if (tag == 4) {
            mWriter.append(mCursor.take(16));
            varint();
            return mCursor.valid();
        }
        string();
        if (tag == 8 || tag == 9) {
            for (unsigned index = 0; index < 3; ++index) { if (!ingredient()) { return false; } }
            if (tag == 8 && !item()) { return false; }
            string();
            varint();
            return mCursor.valid();
        }
        if (tag == 1 || tag == 7) {
            auto start = mCursor.offset();
            auto width = mCursor.signed32();
            auto height = mCursor.signed32();
            mWriter.append(mCursor.since(start));
            auto count = mCursor.var32();
            // The source list bounds the grid; no native 3x3 restriction is assumed.
            if (!mCursor.valid() || width <= 0 || height <= 0
                || static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) != count
                || !ingredients(count)) { return false; }
        } else if (!ingredientList()) { return false; }
        auto outputs = mCursor.var32();
        if (!mCursor.countFits(outputs, 6)) { return false; }
        mWriter.var32(outputs);
        for (std::uint32_t index = 0; index < outputs; ++index) { if (!item()) { return false; } }
        mWriter.append(mCursor.take(16));
        string();
        varint();
        if (tag == 1 || tag == 7) { boolean(); }
        auto hasUnlock = mCursor.boolean();
        if (!mCursor.valid()) { return false; }
        if (!hasUnlock) {
            // Absence has no established equivalent in the required legacy unlock field.
            absentUnlock = true;
        } else {
            auto context = mCursor.signed32();
            auto hasIngredients = mCursor.boolean();
            if (!mCursor.valid() || context < 0 || context > 3 || hasIngredients != (context == 0)) { return false; }
            char encoded = static_cast<char>(context);
            mWriter.append(std::string_view(&encoded, 1));
            if (hasIngredients && !ingredientList()) { return false; }
        }
        varint();
        return mCursor.valid();
    }

    bool unavailable = false;
    bool absentUnlock = false;
    bool unsupported = false;
    bool unknownGrammar = false;
private:
    P2225InventoryCursor& mCursor;
    P2225InventoryWriter& mWriter;
};
} // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225CraftingDataToP1001(
    std::string_view body, std::string& output, P2225CraftingDataDiagnostics* diagnostics = nullptr
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryCursor emptyCursor({});
    detail::P2225InventoryWriter recipes;
    P2225CraftingDataDiagnostics parsed;
    bool unsupported = false;
    constexpr std::uint32_t tags[]{1, 0, 4, 5, 6, 7, 8, 9};
    for (auto tag : tags) {
        auto count = cursor.var32();
        if (!cursor.countFits(count, 1)) { return Status::Malformed; }
        parsed.sourceRecipeCount += count;
        for (std::uint32_t index = 0; index < count; ++index) {
            detail::P2225InventoryWriter recipeWriter;
            recipeWriter.var32(tag << 1); // Legacy recipe tags are signed varints.
            detail::P2225CraftingRecipeReader reader(cursor, recipeWriter);
            if (!reader.recipe(tag)) { return reader.unknownGrammar ? Status::Unsupported : Status::Malformed; }
            unsupported = unsupported || reader.unsupported;
            // Give each filtered recipe exactly one reason, so diagnostics reconcile.
            if (reader.absentUnlock) { ++parsed.filteredAbsentUnlockCount; }
            else if (reader.unavailable) { ++parsed.filteredUnavailableCount; }
            else {
                std::string recipeBytes;
                auto status = recipeWriter.finish(emptyCursor, false, recipeBytes);
                if (status != Status::Converted) { return status; }
                recipes.append(recipeBytes);
                ++parsed.retainedRecipeCount;
            }
        }
    }
    auto tailStart = cursor.offset();
    for (auto fields : {6U, 3U}) {
        auto count = cursor.var32();
        if (!cursor.countFits(count, fields)) { return Status::Malformed; }
        for (std::uint32_t index = 0; index < count; ++index) {
            for (unsigned field = 0; field < fields; ++field) { (void)cursor.signed32(); }
        }
    }
    auto reducers = cursor.var32();
    if (!cursor.countFits(reducers, 2)) { return Status::Malformed; }
    for (std::uint32_t index = 0; index < reducers; ++index) {
        // Packed reducer IDs and potion IDs have no established numeric projection.
        (void)cursor.signed32();
        auto outputs = cursor.var32();
        if (!cursor.countFits(outputs, 2)) { return Status::Malformed; }
        for (std::uint32_t item = 0; item < outputs; ++item) {
            (void)cursor.signed32();
            if (cursor.signed32() < 0) { return Status::Malformed; }
        }
    }
    (void)cursor.boolean();
    if (!cursor.finished()) { return Status::Malformed; }
    std::string recipeBytes;
    auto status = recipes.finish(cursor, unsupported, recipeBytes);
    if (status == Status::Converted) {
        detail::P2225InventoryWriter writer;
        writer.var32(parsed.retainedRecipeCount);
        writer.append(recipeBytes);
        writer.append(cursor.since(tailStart));
        status = writer.finish(cursor, false, output);
    }
    if (diagnostics) { *diagnostics = parsed; }
    return status;
}

} // namespace magicstar::packet_adapters
