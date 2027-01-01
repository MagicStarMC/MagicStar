#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_CRAFTING_DATA_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_CRAFTING_DATA_READER_H_

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

enum class P2225CraftingReadStatus {
  Complete,
  Malformed,
  UnknownGrammar,
  Stopped
};
enum class P2225IngredientKind { Empty, Named, Molang, ItemTag };

// Every span borrows the source packet; callbacks must consume it
// synchronously.
struct P2225IngredientView {
  P2225IngredientKind kind = P2225IngredientKind::Empty;
  std::string_view value;
  std::int32_t metadata = 0;
  std::string_view molang_version;
  std::int32_t count = 0;
  std::string_view raw_bytes;
  std::string_view value_bytes;
  std::string_view count_bytes;
};

struct P2225CraftingUnlockView {
  bool present = false;
  std::int32_t context = 0;
  bool has_ingredients = false;
  std::string_view present_bytes;
  std::string_view context_bytes;
  std::string_view has_ingredients_bytes;
};

namespace detail {
inline constexpr std::array<std::uint32_t, 8> recipeFamilies{1, 0, 4, 5, 6, 7, 8, 9};

template <class Visitor, CatalogWire Format = CatalogWire::Grouped>
class P2225CraftingSourceReader {
 public:
  P2225CraftingSourceReader(P2225InventoryCursor& cursor, Visitor& visitor)
      : cursor_(cursor), visitor_(visitor) {}

  P2225CraftingReadStatus Read() {
    for (auto family : recipeFamilies) {
      auto start = cursor_.offset();
      auto count = cursor_.var32();
      if (!cursor_.countFits(count, 1)) return Malformed();
      visitor_.BeginFamily(family, count, cursor_.since(start));
      for (std::uint32_t index = 0; index < count; ++index) {
        auto tag = family;
        if constexpr (Format == CatalogWire::Classic) {
          tag = static_cast<std::uint32_t>(cursor_.signed32());
          if (!cursor_.valid()) return Malformed();
          // Older BDS sends furnace hints without a requestable network ID.
          // Consume the complete record without publishing a crafting binding.
          if (tag == 2 || tag == 3) {
            cursor_.signed32();
            if (tag == 3) cursor_.signed32();
            P2225ItemView output;
            if (!ReadP2225Item(cursor_, output, Format) || !output.item_id ||
                cursor_.slice().empty() || !cursor_.valid()) return Malformed();
            continue;
          }
          if (std::ranges::find(recipeFamilies, tag) == recipeFamilies.end())
            return P2225CraftingReadStatus::UnknownGrammar;
        }
        visitor_.BeginRecipe(tag);
        if (!Recipe(tag)) return status_;
        if (!visitor_.EndRecipe()) return P2225CraftingReadStatus::Stopped;
      }
      if constexpr (Format == CatalogWire::Classic) break;
    }
    auto tail_start = cursor_.offset();
    visitor_.BeginTail();
    for (auto fields : {6U, 3U}) {
      auto start = cursor_.offset();
      auto count = cursor_.var32();
      if (!cursor_.countFits(count, fields)) return Malformed();
      visitor_.TailVector(fields, count, cursor_.since(start));
      for (std::uint32_t index = 0; index < count; ++index) {
        start = cursor_.offset();
        std::array<std::int32_t, 6> values{};
        for (unsigned field = 0; field < fields; ++field) {
          values[field] = cursor_.signed32();
        }
        if (!cursor_.valid()) return Malformed();
        visitor_.TailTuple(fields, values, cursor_.since(start));
      }
    }
    auto start = cursor_.offset();
    auto reducers = cursor_.var32();
    if (!cursor_.countFits(reducers, 2)) return Malformed();
    visitor_.Reducers(reducers, cursor_.since(start));
    for (std::uint32_t index = 0; index < reducers; ++index) {
      start = cursor_.offset();
      auto input = cursor_.signed32();
      auto input_bytes = cursor_.since(start);
      start = cursor_.offset();
      auto outputs = cursor_.var32();
      if (!cursor_.countFits(outputs, 2)) return Malformed();
      visitor_.ReducerInput(input, input_bytes, outputs, cursor_.since(start));
      for (std::uint32_t item = 0; item < outputs; ++item) {
        start = cursor_.offset();
        auto id = cursor_.signed32();
        auto count = cursor_.signed32();
        if (!cursor_.valid() || count < 0) return Malformed();
        visitor_.ReducerOutput(id, count, cursor_.since(start));
      }
    }
    start = cursor_.offset();
    auto clear = cursor_.boolean();
    if (!cursor_.finished()) return Malformed();
    visitor_.Clear(clear, cursor_.since(start));
    visitor_.EndTail(cursor_.since(tail_start));
    return P2225CraftingReadStatus::Complete;
  }

 private:
  P2225CraftingReadStatus Malformed() {
    status_ = P2225CraftingReadStatus::Malformed;
    return status_;
  }
  bool Valid() {
    if (!cursor_.valid()) {
      Malformed();
      return false;
    }
    return true;
  }
  bool Station(std::uint32_t tag) {
    auto start = cursor_.offset();
    const auto station = cursor_.slice();
    if constexpr (requires { visitor_.Station(tag, station); }) visitor_.Station(tag, station);
    visitor_.Raw(cursor_.since(start));
    return Valid();
  }
  bool Varint() {
    auto start = cursor_.offset();
    (void)cursor_.var32();
    visitor_.Raw(cursor_.since(start));
    return Valid();
  }
  bool NetworkId() {
    const auto start = cursor_.offset();
    const auto id = cursor_.var32();
    if constexpr (requires { visitor_.NetworkId(id); }) visitor_.NetworkId(id);
    visitor_.Raw(cursor_.since(start));
    return Valid();
  }
  bool Ingredient() {
    if constexpr (Format == CatalogWire::Classic) {
      const auto type = cursor_.byte();
      const auto number = [&] { return std::bit_cast<std::int16_t>(ReadP2225ItemFixed16(cursor_)); };
      std::int16_t id = 0;
      std::int32_t metadata = 32767;
      std::string_view value;
      switch (type) {
      case 0: break;
      case 1:
        id = number();
        if (id) metadata = number();
        break;
      case 2: value = cursor_.slice(); metadata = cursor_.byte(); break;
      case 3: case 5: value = cursor_.slice(); break;
      case 4: value = cursor_.slice(); metadata = number(); break;
      default: status_ = P2225CraftingReadStatus::UnknownGrammar; return false;
      }
      const auto count = cursor_.signed32();
      if (!Valid() || count < 0) return false;
      visitor_.ClassicIngredient(type, id, value, metadata, count);
      return true;
    }
    P2225IngredientView view;
    auto begin = cursor_.offset();
    auto variant = cursor_.var32();
    if (!Valid()) return false;
    if (variant == 0) {
      view.metadata = cursor_.signed32();
    } else if (variant == 1) {
      auto type = cursor_.slice();
      if (!Valid()) return false;
      if (type == "name")
        view.kind = P2225IngredientKind::Named;
      else if (type == "molang")
        view.kind = P2225IngredientKind::Molang;
      else if (type == "item_tag")
        view.kind = P2225IngredientKind::ItemTag;
      else {
        status_ = P2225CraftingReadStatus::UnknownGrammar;
        return false;
      }
      auto start = cursor_.offset();
      view.value = cursor_.slice();
      view.value_bytes = cursor_.since(start);
      if (view.kind == P2225IngredientKind::Molang) {
        view.molang_version = cursor_.take(2);
        if (!Valid()) return false;
      } else {
        view.metadata = cursor_.signed32();
      }
    } else {
      status_ = P2225CraftingReadStatus::UnknownGrammar;
      return false;
    }
    auto start = cursor_.offset();
    view.count = cursor_.signed32();
    if (!Valid() || view.count < 0) {
      Malformed();
      return false;
    }
    view.count_bytes = cursor_.since(start);
    view.raw_bytes = cursor_.since(begin);
    visitor_.Ingredient(view);
    return true;
  }
  bool Ingredients(std::uint32_t count) {
    if (!cursor_.countFits(count, Format == CatalogWire::Classic ? 2 : 3)) {
      Malformed();
      return false;
    }
    for (std::uint32_t index = 0; index < count; ++index) {
      if (!Ingredient()) return false;
    }
    return true;
  }
  bool IngredientList() {
    auto start = cursor_.offset();
    auto count = cursor_.var32();
    visitor_.IngredientList(count, cursor_.since(start));
    return Ingredients(count);
  }
  bool Item() {
    P2225ItemView view;
    if (!ReadP2225Item(cursor_, view, Format)) {
      Malformed();
      return false;
    }
    visitor_.Item(view);
    return true;
  }
  bool Recipe(std::uint32_t tag) {
    if (tag == 4) {
      visitor_.Raw(cursor_.take(16));
      return NetworkId();
    }
    const auto name_start = cursor_.offset();
    const auto name = cursor_.slice();
    if (!Valid()) return false;
    if constexpr (requires { visitor_.RecipeName(name); }) {
      visitor_.RecipeName(name);
    }
    visitor_.Raw(cursor_.since(name_start));
    if (tag == 8 || tag == 9) {
      for (unsigned index = 0; index < 3; ++index) {
        if (!Ingredient()) return false;
      }
      if (tag == 8 && !Item()) return false;
      return Station(tag) && NetworkId();
    }
    if (tag == 1 || tag == 7) {
      auto start = cursor_.offset();
      auto width = cursor_.signed32();
      auto height = cursor_.signed32();
      auto dimensions = cursor_.since(start);
      start = cursor_.offset();
      auto cells = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
      auto count = Format == CatalogWire::Classic ? static_cast<std::uint32_t>(cells) : cursor_.var32();
      if (!Valid() || width <= 0 || height <= 0 || cells != count) {
        Malformed();
        return false;
      }
      visitor_.Grid(width, height, dimensions, count, cursor_.since(start));
      if (!Ingredients(count)) return false;
    } else if (!IngredientList())
      return false;
    auto start = cursor_.offset();
    auto outputs = cursor_.var32();
    if (!cursor_.countFits(outputs, Format == CatalogWire::Classic ? 1 : 6)) {
      Malformed();
      return false;
    }
    visitor_.Outputs(outputs, cursor_.since(start));
    for (std::uint32_t index = 0; index < outputs; ++index) {
      if (!Item()) return false;
    }
    visitor_.Raw(cursor_.take(16));
    if (!Station(tag) || !Varint()) return false;
    if (tag == 1 || tag == 7) {
      start = cursor_.offset();
      (void)cursor_.boolean();
      if constexpr (requires { visitor_.Symmetry(cursor_.since(start)); })
        visitor_.Symmetry(cursor_.since(start));
      else visitor_.Raw(cursor_.since(start));
    }
    P2225CraftingUnlockView unlock;
    start = cursor_.offset();
    unlock.present = Format == CatalogWire::Classic || cursor_.boolean();
    unlock.present_bytes = cursor_.since(start);
    if (!Valid()) return false;
    if (unlock.present) {
      start = cursor_.offset();
      unlock.context = Format == CatalogWire::Classic ? cursor_.byte() : cursor_.signed32();
      unlock.context_bytes = cursor_.since(start);
      start = cursor_.offset();
      unlock.has_ingredients = Format == CatalogWire::Classic ? unlock.context == 0 : cursor_.boolean();
      unlock.has_ingredients_bytes = cursor_.since(start);
      if (!Valid() || unlock.context < 0 || unlock.context > 3 ||
          unlock.has_ingredients != (unlock.context == 0)) {
        Malformed();
        return false;
      }
    }
    visitor_.UnlockHeader(unlock);
    if (unlock.has_ingredients && !IngredientList()) return false;
    return NetworkId();
  }
  P2225InventoryCursor& cursor_;
  Visitor& visitor_;
  P2225CraftingReadStatus status_ = P2225CraftingReadStatus::Malformed;
};
}  // namespace detail

template <class Visitor>
[[nodiscard]] inline P2225CraftingReadStatus ReadP2225CraftingData(
    detail::P2225InventoryCursor& cursor, Visitor& visitor) {
  return detail::P2225CraftingSourceReader<Visitor>(cursor, visitor).Read();
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_CRAFTING_DATA_READER_H_
