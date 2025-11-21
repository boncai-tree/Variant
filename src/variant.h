#pragma once

#include <cassert>
#include <functional>
#include <memory>
#include <type_traits>

namespace ct {

template <typename... Types>
class Variant;

template <typename T_>
struct InPlaceType {
  static constexpr InPlaceType instance() {
    return InPlaceType();
  }
};

template <std::size_t index>
struct InPlaceIndex {
  static constexpr InPlaceIndex instance() {
    return InPlaceIndex();
  }
};

template <std::size_t index>
constexpr InPlaceIndex<index> in_place_index = InPlaceIndex<index>::instance();

template <typename T_>
constexpr InPlaceType<T_> in_place_type = InPlaceType<T_>::instance();

inline constexpr std::size_t variant_npos = -1;

struct BadVariantAccess : std::exception {
  const char* what() const noexcept override {
    return "bad variant access";
  }
};

namespace detail {

template <typename... Ts_>
struct first_impl;

template <typename First, typename... Rest>
struct first_impl<First, Rest...> {
  using type = First;
};

template <typename... Ts_>
using First = typename first_impl<Ts_...>::type;

template <typename T, typename List>
struct converting_constructor_chosen;

template <typename T, template <typename...> typename List, typename... Ts>
struct converting_constructor_chosen<T, List<Ts...>> {
  template <typename Ti>
  struct list_init_ok {
    struct array {
      Ti x[1];
    };

    template <typename X, typename = decltype(array{{std::declval<X>()}})>
    static std::true_type test(int);

    template <typename>
    static std::false_type test(...);

    static constexpr bool value = decltype(test<T>(0))::value;
  };

  template <typename Ti, bool fits = list_init_ok<Ti>::value>
  struct Foo;

  template <typename Ti>
  struct Foo<Ti, true> {
    static Ti& foo(Ti);
  };

  template <typename Ti>
  struct Foo<Ti, false> {
    static Ti& foo(Ti) = delete;
  };

  template <typename Ti, typename = void>
  struct matches_for {
    static constexpr bool value = false;
  };

  template <typename Ti>
  struct matches_for<Ti, std::void_t<std::remove_reference_t<decltype(Foo<Ti>::foo(std::declval<T>()))>>> {
    static constexpr bool value = true;
  };

  template <typename... Ts_>
  struct matching_type;

  template <typename First, typename... Rest>
  struct matching_type<First, Rest...> {
    using type = std::conditional_t<
        matches_for<std::remove_cvref_t<First>>::value,
        std::remove_cvref_t<First>,
        typename matching_type<Rest...>::type>;
  };

  template <typename T_>
  struct matching_type<T_> {
    using type = T_;
  };

  using type = typename matching_type<Ts...>::type;
  static constexpr bool value = (matches_for<Ts>::value + ...) == 1;
};

template <typename... Ts>
constexpr Variant<Ts...> derived_as_variant_impl(const Variant<Ts...>&);

template <typename DerivedType>
using cast_to_variant_t = decltype(derived_as_variant_impl(std::declval<DerivedType>()));

template <typename DerivedType>
struct variant_size_impl {
  static constexpr std::size_t value = variant_size_impl<cast_to_variant_t<std::remove_cvref_t<DerivedType>>>::value;
};

template <template <typename...> typename List, typename... Ts>
struct variant_size_impl<List<Ts...>> {
  static constexpr std::size_t value = sizeof...(Ts);
};

template <std::size_t index, typename VariantType>
struct variant_alternative_impl;

template <template <typename...> typename List, typename First, typename... Rest>
struct variant_alternative_impl<0, List<First, Rest...>> {
  using type = First;
};

template <template <typename...> typename List, std::size_t index, typename First, typename... Rest>
struct variant_alternative_impl<index, List<First, Rest...>> {
  using type = typename variant_alternative_impl<index - 1, Variant<Rest...>>::type;
};

template <template <typename...> typename List, std::size_t index, typename... Ts>
struct variant_alternative_impl<index, const List<Ts...>> {
  using type = const typename variant_alternative_impl<index, Variant<Ts...>>::type;
};

template <typename T, typename List>
struct index_of_unique_impl;

template <typename T, template <typename...> typename List, typename... Ts>
struct index_of_unique_impl<T, List<Ts...>> {
  static constexpr std::size_t compute() {
    std::size_t index = 0;
    auto check = [&index](bool match) -> bool {
      if (match) {
        return true;
      }
      ++index;
      return false;
    };
    (check(std::is_same_v<T, Ts>) || ...);
    return index == sizeof...(Ts) ? variant_npos : index;
  }

  static constexpr std::size_t value = compute();
};

template <typename T, typename List>
inline constexpr std::size_t index_of_unique = index_of_unique_impl<T, List>::value;

template <typename T, typename List>
struct count_entry_impl;

template <typename T, template <typename...> typename List, typename... Ts>
struct count_entry_impl<T, List<Ts...>> {
  static constexpr std::size_t value = (std::is_same_v<T, Ts> + ...);
};

template <typename T, typename List>
static constexpr std::size_t count_entry = count_entry_impl<T, List>::value;

template <typename T_, typename List>
struct contains_impl;

template <typename T_, template <typename...> typename List, typename... Ts_>
struct contains_impl<T_, List<Ts_...>> {
  static constexpr bool value = index_of_unique<T_, List<Ts_...>> != variant_npos;
};

template <typename T_, typename List>
inline constexpr bool contains = contains_impl<T_, List>::value;

template <template <typename> typename Trait, typename... Types>
constexpr bool all_is = (Trait<Types>::value && ...);

template <template <typename> typename Trait, typename... Types>
constexpr bool someone_is_not = !all_is<Trait, Types...>;

namespace storage_methods {

template <std::size_t index>
constexpr auto& get_by_index(auto& stor) {
  if constexpr (index == 0) {
    return stor.first;
  } else {
    return get_by_index<index - 1>(stor.rest);
  }
}

template <typename T>
constexpr auto& get_by_type(auto& stor) {
  using StorType = std::remove_cvref_t<decltype(stor)>;
  return get_by_index<index_of_unique<T, StorType>>(stor);
}

} // namespace storage_methods

template <typename... Types>
struct Storage;

template <typename First, typename... Rest>
struct Storage<First, Rest...> {
  using StoredType = std::remove_const_t<First>;

  constexpr Storage() {}

  constexpr Storage(const Storage& other, std::size_t index)
      : Storage() {
    copy(index, other);
  }

  constexpr Storage(Storage&& other, std::size_t index)
      : Storage() {
    move(index, std::move(other));
  }

  template <std::size_t index, typename... Args>
  constexpr Storage(InPlaceIndex<index> /* unused */, Args&&... args)
      : Storage() {
    if constexpr (index == 0) {
      std::construct_at(std::addressof(first), std::forward<Args>(args)...);
    } else {
      std::construct_at(std::addressof(rest), InPlaceIndex<index - 1>(), std::forward<Args>(args)...);
    }
  }

  constexpr Storage(const Storage& other)
    requires (all_is<std::is_trivially_copy_constructible, First, Rest...>)
  = default;

  constexpr Storage& operator=(const Storage& other)
    requires (all_is<std::is_trivially_copy_assignable, First, Rest...>)
  = default;

  constexpr Storage(Storage&& other)
    requires (all_is<std::is_trivially_move_constructible, First, Rest...>)
  = default;

  constexpr Storage& operator=(Storage&& other)
    requires (all_is<std::is_trivially_move_assignable, First, Rest...>)
  = default;

  constexpr ~Storage()
    requires (all_is<std::is_trivially_destructible, First, Rest...>)
  = default;

  constexpr ~Storage()
    requires (
        all_is<std::is_destructible, First, Rest...> && someone_is_not<std::is_trivially_destructible, First, Rest...>
    )
  {}

  constexpr ~Storage()
    requires (someone_is_not<std::is_destructible, First, Rest...>)
  = delete;

  constexpr void destroy(std::size_t index) {
    if (index == 0) {
      first.~StoredType();
    } else {
      rest.destroy(index - 1);
    }
  }

  template <typename Type, typename... Args>
  constexpr void construct_at_by_type(Args&&... args) {
    return construct_at_by_index<index_of_unique<Type, Variant<First, Rest...>>>(std::forward<Args>(args)...);
  }

  template <std::size_t index, typename... Args>
  constexpr void construct_at_by_index(Args&&... args) {
    if constexpr (index == 0) {
      std::construct_at(std::addressof(first), std::forward<Args>(args)...);
    } else {
      std::construct_at(std::addressof(rest));
      rest.template construct_at_by_index<index - 1>(std::forward<Args>(args)...);
    }
  }

  constexpr void copy(std::size_t index, const Storage& other) {
    if (index == 0) {
      std::construct_at(std::addressof(first), other.first);
    } else {
      std::construct_at(std::addressof(rest));
      rest.copy(index - 1, other.rest);
    }
  }

  constexpr void move(std::size_t index, Storage&& other) {
    if (index == 0) {
      std::construct_at(std::addressof(first), std::move(other.first));
    } else {
      std::construct_at(std::addressof(rest));
      rest.move(index - 1, std::move(other.rest));
    }
  }

  union {
    StoredType first;
    Storage<Rest...> rest;
  };
};

template <>
struct Storage<> {
  constexpr void copy(std::size_t /*index*/, const Storage& /*other*/) {}

  constexpr void move(std::size_t /*index*/, const Storage& /*other*/) {}

  constexpr void destroy(std::size_t /*index*/) {}

  template <std::size_t index, typename... Args>
  constexpr void construct_at_by_index(Args&&... /*args*/) {}

  template <std::size_t index, typename... Args>
  constexpr Storage(InPlaceIndex<index> /*unused*/, Args&&...) {}

  constexpr Storage() = default;
};
} // namespace detail

template <typename VariantType>
constexpr std::size_t variant_size = detail::variant_size_impl<std::remove_cvref_t<VariantType>>::value;

template <std::size_t index, typename VariantType>
using variant_alternative = typename detail::variant_alternative_impl<index, VariantType>::type;

template <std::size_t Value, std::size_t... Sizes>
struct encode_impl;

template <std::size_t Value, std::size_t FirstSize>
struct encode_impl<Value, FirstSize> {
  using type = std::index_sequence<Value % FirstSize>;
};

template <std::size_t Value, std::size_t FirstSize, std::size_t... RestSizes>
struct encode_impl<Value, FirstSize, RestSizes...> {
  static constexpr std::size_t first_index = Value % FirstSize;
  static constexpr std::size_t remainder = Value / FirstSize;

  using rest_encode = typename encode_impl<remainder, RestSizes...>::type;

  template <std::size_t... Is>
  static constexpr std::index_sequence<first_index, Is...> concat(std::index_sequence<Is...>) {
    return {};
  }

  using type = decltype(concat(rest_encode{}));
};

template <std::size_t Value, std::size_t... Sizes>
using encode = typename encode_impl<Value, Sizes...>::type;

template <typename R, std::size_t TotalSize, typename Visitor, typename... Variants>
struct compile_time_for {
  using F = R (*)(Visitor, Variants...);

  template <typename ISeq>
  struct helper;

  template <std::size_t... I>
  struct helper<std::index_sequence<I...>> {
    template <typename Seq>
    struct function;

    template <std::size_t... code>
    struct function<std::index_sequence<code...>> {
      static constexpr R call(Visitor vis, Variants... vars) {
        return std::forward<Visitor>(vis)(get<code>(std::forward<Variants>(vars))...);
      }
    };

    static constexpr std::array<F, TotalSize> table() {
      return {&function<encode<I, variant_size<Variants>...>>::call...};
    }
  };
};

template <typename Res, typename Visitor, typename... Variants>
constexpr auto make_visit_table() {
  constexpr std::size_t total = (variant_size<Variants> * ...);
  return compile_time_for<Res, total, Visitor, Variants...>::template helper<std::make_index_sequence<total>>::table();
}

template <typename Res, typename Visitor, typename... Variants>
constexpr Res visit(Visitor&& vis, Variants&&... vars) {
  if ((vars.valueless_by_exception() || ...)) {
    throw ct::BadVariantAccess();
  }
  constexpr auto table = make_visit_table<Res, Visitor&&, Variants&&...>();
  std::size_t index = 0;
  std::size_t multiplier = 1;
  std::size_t sizes[] = {variant_size<Variants>...};
  std::size_t var_indices[sizeof...(Variants)] = {vars.index()...};
  for (std::size_t i = 0; i < sizeof...(Variants); ++i) {
    index += var_indices[i] * multiplier;
    multiplier *= sizes[i];
  }
  return table[index](std::forward<Visitor>(vis), std::forward<Variants>(vars)...);
}

template <typename Visitor, typename... Variants>
constexpr decltype(auto) visit(Visitor&& vis, Variants&&... vars) {
  using Res = decltype(std::declval<Visitor&&>()(get<0>(std::declval<Variants>())...));
  return ct::visit<Res>(std::forward<Visitor>(vis), std::forward<Variants>(vars)...);
}

template <typename T, typename... Ts_>
constexpr bool holds_alternative(const Variant<Ts_...>& variant) noexcept {
  return variant.index() == detail::index_of_unique<T, Variant<Ts_...>>;
}

template <typename Res, typename... Ts>
constexpr const Res& get(const Variant<Ts...>& variant) {
  if (!holds_alternative<Res>(variant)) {
    throw BadVariantAccess();
  }
  return detail::storage_methods::get_by_type<Res>(variant.storage);
}

template <typename Res, typename... Ts>
constexpr Res& get(Variant<Ts...>& variant) {
  if (!holds_alternative<Res>(variant)) {
    throw BadVariantAccess();
  }
  return detail::storage_methods::get_by_type<Res>(variant.storage);
}

template <typename Res, typename... Ts>
constexpr const Res&& get(const Variant<Ts...>&& variant) {
  if (!holds_alternative<Res>(variant)) {
    throw BadVariantAccess();
  }
  return static_cast<const Res&&>(detail::storage_methods::get_by_type<Res>(variant.storage));
}

template <typename Res, typename... Ts>
constexpr Res&& get(Variant<Ts...>&& variant) {
  if (!holds_alternative<Res>(variant)) {
    throw BadVariantAccess();
  }
  return std::move(detail::storage_methods::get_by_type<Res>(variant.storage));
}

template <std::size_t index, typename... Ts>
constexpr const variant_alternative<index, Variant<Ts...>>& get(const Variant<Ts...>& variant) {
  if (index != variant.index()) {
    throw BadVariantAccess();
  }
  return detail::storage_methods::get_by_index<index>(variant.storage);
}

template <std::size_t index, typename... Ts>
constexpr variant_alternative<index, Variant<Ts...>>& get(Variant<Ts...>& variant) {
  if (index != variant.index()) {
    throw BadVariantAccess();
  }
  return detail::storage_methods::get_by_index<index>(variant.storage);
}

template <std::size_t index, typename... Ts>
constexpr const variant_alternative<index, Variant<Ts...>>&& get(const Variant<Ts...>&& variant) {
  if (index != variant.index()) {
    throw BadVariantAccess();
  }
  return static_cast<const variant_alternative<index, Variant<Ts...>>&&>(
      detail::storage_methods::get_by_index<index>(variant.storage)
  );
}

template <std::size_t index, typename... Ts>
constexpr variant_alternative<index, Variant<Ts...>>&& get(Variant<Ts...>&& variant) {
  if (index != variant.index()) {
    throw BadVariantAccess();
  }
  return std::move(detail::storage_methods::get_by_index<index>(variant.storage));
}

template <typename... Ts>
class Variant {
  static_assert(sizeof...(Ts) > 0);
  using Storage = detail::Storage<Ts...>;
  using First = detail::First<Ts...>;

public:
  constexpr Variant() noexcept(std::is_nothrow_default_constructible_v<First>)
    requires (std::is_default_constructible_v<First>)
      : index_(0)
      , storage() {
    std::construct_at(std::addressof(storage.first));
  }

  constexpr Variant(const Variant& other)
    requires (detail::all_is<std::is_trivially_copy_constructible, Ts...>)
  = default;

  constexpr Variant(const Variant& other)
    requires (detail::all_is<std::is_copy_constructible, Ts...> &&
              detail::someone_is_not<std::is_trivially_copy_constructible, Ts...>)
      : index_(other.index_)
      , storage(other.storage, other.index_) {}

  constexpr Variant(const Variant& other)
    requires (detail::someone_is_not<std::is_copy_constructible, Ts...>)
  = delete;

  constexpr Variant& operator=(const Variant& other)
    requires (detail::all_is<std::is_trivially_copy_constructible, Ts...> &&
              detail::all_is<std::is_trivially_copy_assignable, Ts...>)
  = default;

  constexpr Variant& operator=(const Variant& other) noexcept(
      detail::all_is<std::is_nothrow_copy_constructible, Ts...> &&
      detail::all_is<std::is_nothrow_copy_assignable, Ts...>
  )
    requires (
        detail::all_is<std::is_copy_constructible, Ts...> && detail::all_is<std::is_copy_assignable, Ts...> &&
        (detail::someone_is_not<std::is_trivially_copy_constructible, Ts...> ||
         detail::someone_is_not<std::is_trivially_copy_assignable, Ts...>)
    )
  {
    if (this != &other) {
      if (index() == other.index()) {
        auto vis = []<typename T1, typename T2>(T1& lhs, T2 const& rhs) {
          if constexpr (std::is_same_v<T1, T2>) {
            lhs = rhs;
          }
        };
        ct::visit(vis, *this, other);
      } else {
        auto vis = [this, &other]<typename T>(const T& obj) {
          if constexpr (std::is_nothrow_copy_constructible_v<T> || !std::is_nothrow_move_constructible_v<T>) {
            (*this).template emplace<T>(obj);
          } else {
            *this = Variant(other);
          }
        };
        ct::visit(vis, other);
      }
    }
    return *this;
  }

  constexpr Variant& operator=(const Variant& other)
    requires (detail::someone_is_not<std::is_copy_assignable, Ts...>)
  = delete;

  constexpr Variant(Variant&& other) noexcept(detail::all_is<std::is_nothrow_move_constructible, Ts...>)
    requires (detail::all_is<std::is_trivially_move_constructible, Ts...>)
  = default;

  constexpr Variant(Variant&& other) noexcept(detail::all_is<std::is_nothrow_move_constructible, Ts...>)
    requires (detail::all_is<std::is_move_constructible, Ts...> &&
              detail::someone_is_not<std::is_trivially_move_constructible, Ts...>)
      : index_(other.index_)
      , storage(std::move(other.storage), other.index_) {}

  constexpr Variant(Variant&& other)
    requires (detail::someone_is_not<std::is_move_constructible, Ts...>)
  = delete;

  constexpr Variant& operator=(Variant&& other)
    requires (detail::all_is<std::is_trivially_move_constructible, Ts...> &&
              detail::all_is<std::is_trivially_move_assignable, Ts...>)
  = default;

  constexpr Variant& operator=(Variant&& other) noexcept(
      detail::all_is<std::is_nothrow_move_constructible, Ts...> &&
      detail::all_is<std::is_nothrow_move_assignable, Ts...>
  )
    requires (
        detail::all_is<std::is_move_constructible, Ts...> && detail::all_is<std::is_move_assignable, Ts...> &&
        (detail::someone_is_not<std::is_trivially_move_constructible, Ts...> ||
         detail::someone_is_not<std::is_trivially_move_assignable, Ts...>)
    )
  {
    if (this != &other) {
      if (index() == other.index()) {
        auto vis = []<typename T1, typename T2>(T1& lhs, T2& rhs) {
          if constexpr (std::is_same_v<T1, T2>) {
            lhs = std::move(rhs);
          }
        };
        ct::visit(vis, *this, other);
      } else {
        reset();
        move_data_from(std::move(other));
      }
    }
    return *this;
  }

  constexpr void move_data_from(Variant&& other) {
    assert(valueless_by_exception());
    storage.move(other.index(), std::move(other.storage));
    index_ = other.index();
  }

  constexpr Variant& operator=(Variant&& other)
    requires (detail::someone_is_not<std::is_move_assignable, Ts...>)
  = delete;

  template <typename U>
  constexpr Variant(U&& value) noexcept(noexcept(std::is_nothrow_constructible_v<std::remove_cvref_t<U>, U&&>))
    requires (sizeof...(Ts) > 0 && !std::is_same_v<std::remove_cvref_t<U>, Variant> &&
              (detail::count_entry<std::remove_cvref_t<U>, Variant<std::remove_cvref_t<Ts>...>> == 1))
      : index_(detail::index_of_unique<std::remove_cvref_t<U>, Variant<std::remove_cvref_t<Ts>...>>)
      , storage() {
    storage.template construct_at_by_index<
        detail::index_of_unique<std::remove_cvref_t<U>, Variant<std::remove_cvref_t<Ts>...>>>(std::forward<U>(value));
  }

  template <typename U>
  constexpr Variant(
      U&& value
  ) noexcept(std::is_nothrow_constructible_v<typename detail::converting_constructor_chosen<U&&, Variant>::type, U&&>)
    requires (sizeof...(Ts) > 0 && !std::is_same_v<std::remove_cvref_t<U>, Variant> &&
              !(detail::count_entry<std::remove_cvref_t<U>, Variant<std::remove_cvref_t<Ts>...>> == 1) &&
              detail::converting_constructor_chosen<U &&, Variant>::value)
      : index_(detail::index_of_unique<typename detail::converting_constructor_chosen<U&&, Variant>::type, Variant>)
      , storage() {
    storage.template construct_at_by_index<
        detail::index_of_unique<typename detail::converting_constructor_chosen<U&&, Variant>::type, Variant>>(
        std::forward<U>(value)
    );
  }

  template <typename T>
  constexpr Variant& operator=(T&& value) noexcept(
      std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&> &&
      std::is_nothrow_assignable_v<std::remove_cvref_t<T>, T&&>
  )
    requires (
        sizeof...(Ts) > 0 && !std::is_same_v<std::remove_cvref_t<T>, Variant> &&
        (detail::count_entry<std::remove_cvref_t<T>, Variant<std::remove_cvref_t<Ts>...>> == 1)
    )
  {
    constexpr std::size_t ind = detail::index_of_unique<std::remove_cvref_t<T>, Variant>;
    if (index() == ind) {
      ct::get<ind>(*this) = std::forward<T>(value);
    } else {
      if constexpr (std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&> ||
                    !std::is_nothrow_move_constructible_v<std::remove_cvref_t<T>>) {
        emplace<ind>(std::forward<T>(value));
      } else {
        emplace<ind>(std::remove_cvref_t<T>(std::forward<T>(value)));
      }
    }
    return *this;
  }

  template <typename T>
  constexpr Variant& operator=(T&& value) noexcept(
      std::is_nothrow_constructible_v<typename detail::converting_constructor_chosen<T&&, Variant>::type, T&&> &&
      std::is_nothrow_assignable_v<typename detail::converting_constructor_chosen<T&&, Variant>::type, T&&>
  )
    requires (
        sizeof...(Ts) > 0 && !std::is_same_v<std::remove_cvref_t<T>, Variant> &&
        !(detail::count_entry<std::remove_cvref_t<T>, Variant<std::remove_cvref_t<Ts>...>> == 1) &&
        detail::converting_constructor_chosen<T &&, Variant>::value
    )
  {
    using chosen_type = typename detail::converting_constructor_chosen<T&&, Variant>::type;
    constexpr std::size_t ind = detail::index_of_unique<chosen_type, Variant>;
    if (index() == ind) {
      ct::get<ind>(*this) = std::forward<T>(value);
    } else {
      if constexpr (std::is_nothrow_constructible_v<chosen_type, T&&> ||
                    !std::is_nothrow_move_constructible_v<chosen_type>) {
        emplace<ind>(std::forward<T>(value));
      } else {
        emplace<ind>(chosen_type(std::forward<T>(value)));
      }
    }
    return *this;
  }

  constexpr ~Variant()
    requires (detail::all_is<std::is_trivially_destructible, Ts...>)
  = default;

  constexpr ~Variant()
    requires (
        detail::all_is<std::is_destructible, Ts...> && detail::someone_is_not<std::is_trivially_destructible, Ts...>
    )
  {
    reset();
  }

  constexpr ~Variant()
    requires (detail::someone_is_not<std::is_destructible, Ts...>)
  = delete;

  template <typename T_, typename... Args>
  constexpr Variant(InPlaceType<T_> /* unused */, Args&&... types)
    requires (detail::contains<T_, Variant> && std::is_constructible_v<T_, Args && ...>)
      : index_(detail::index_of_unique<T_, Variant>)
      , storage(InPlaceIndex<detail::index_of_unique<T_, Variant>>(), std::forward<Args>(types)...) {}

  template <std::size_t index, typename... Args>
  constexpr Variant(InPlaceIndex<index> in_place, Args&&... types)
    requires (index < sizeof...(Ts) && std::is_constructible_v<variant_alternative<index, Variant>, Args && ...>)
      : index_(index)
      , storage(in_place, std::forward<Args>(types)...) {}

  constexpr std::size_t index() const noexcept {
    return index_;
  }

  constexpr bool valueless_by_exception() const {
    return index_ == variant_npos;
  }

  template <std::size_t I, class U, class... Args>
  constexpr variant_alternative<I, Variant>& emplace(std::initializer_list<U> il, Args&&... args) {
    reset();
    storage.template construct_at_by_index<I>(il, std::forward<Args>(args)...);
    index_ = I;
    return detail::storage_methods::get_by_index<I>(storage);
  }

  template <std::size_t I, class... Args>
  constexpr variant_alternative<I, Variant>& emplace(Args&&... args) {
    reset();
    storage.template construct_at_by_index<I>(std::forward<Args>(args)...);
    index_ = I;
    return detail::storage_methods::get_by_index<I>(storage);
  }

  template <typename T, typename... Args>
  constexpr T& emplace(Args&&... args) {
    return emplace<detail::index_of_unique<T, Variant>>(std::forward<Args>(args)...);
  }

  template <typename T, typename U, typename... Args>
  constexpr T& emplace(std::initializer_list<U> il, Args&&... args) {
    return emplace<detail::index_of_unique<T, Variant>>(il, std::forward<Args>(args)...);
  }

  constexpr void swap(Variant& rhs) noexcept(
      detail::all_is<std::is_nothrow_move_constructible, Ts...> && detail::all_is<std::is_nothrow_swappable, Ts...>
  ) {
    if (valueless_by_exception() && rhs.valueless_by_exception()) {
      // do nothing
    } else if (index() == rhs.index()) {
      ct::visit(
          []<typename T, typename U>(T& lhs, U& rhs) -> void {
            if constexpr (std::is_same_v<T, U>) {
              using std::swap;
              swap(lhs, rhs);
            }
          },
          *this,
          rhs
      );
    } else if (!valueless_by_exception() && !rhs.valueless_by_exception()) {
      Variant tmp(std::move(*this));

      reset();
      move_data_from(std::move(rhs));

      rhs.reset();
      rhs.move_data_from(std::move(tmp));
    } else if (rhs.valueless_by_exception()) {
      rhs.reset();
      rhs.move_data_from(std::move(*this));

      reset();
    } else {
      rhs.swap(*this);
    }
  }

  constexpr void reset() noexcept {
    if (!valueless_by_exception()) {
      storage.destroy(index());
    }
    index_ = -1;
  }

  std::size_t index_;
  Storage storage;
};

template <typename... Ts>
constexpr void swap(Variant<Ts...>& lhs, Variant<Ts...>& rhs) noexcept(noexcept(lhs.swap(rhs))) {
  lhs.swap(rhs);
}

template <std::size_t index, typename... Ts>
constexpr const variant_alternative<index, Variant<Ts...>>* get_if(const Variant<Ts...>* variant) noexcept {
  if (variant != nullptr && variant->index() == index) {
    return std::addressof(get<index>(*variant));
  } else {
    return nullptr;
  }
}

template <std::size_t index, typename... Ts>
constexpr variant_alternative<index, Variant<Ts...>>* get_if(Variant<Ts...>* variant) noexcept {
  if (variant != nullptr && variant->index() == index) {
    return std::addressof(get<index>(*variant));
  } else {
    return nullptr;
  }
}

template <typename T, typename... Ts>
constexpr const T* get_if(const Variant<Ts...>* variant) noexcept {
  if (variant != nullptr && holds_alternative<T>(*variant)) {
    return std::addressof(get<T>(*variant));
  } else {
    return nullptr;
  }
}

template <typename T, typename... Ts>
constexpr T* get_if(Variant<Ts...>* variant) noexcept {
  if (variant != nullptr && holds_alternative<T>(*variant)) {
    return std::addressof(get<T>(*variant));
  } else {
    return nullptr;
  }
}

template <typename... Ts>
constexpr bool operator<(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs) {
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return true;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  }
  if (lhs.index() == rhs.index()) {
    auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) -> bool {
      if constexpr (std::is_same_v<T, U>) {
        return lhs < rhs;
      }
      return false;
    };
    return ct::visit(visitor, lhs, rhs);
  } else {
    return lhs.index() < rhs.index();
  }
}

template <typename... Ts>
constexpr bool operator>(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs) {
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return false;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return true;
  }
  if (lhs.index() == rhs.index()) {
    auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) -> bool {
      if constexpr (std::is_same_v<T, U>) {
        return lhs > rhs;
      }
      return false;
    };
    return ct::visit(visitor, lhs, rhs);
  } else {
    return lhs.index() > rhs.index();
  }
}

template <typename... Ts>
constexpr bool operator==(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs) {
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return true;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return false;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  }
  if (lhs.index() == rhs.index()) {
    auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) -> bool {
      if constexpr (std::is_same_v<T, U>) {
        return lhs == rhs;
      }
      return false;
    };
    return ct::visit(visitor, lhs, rhs);
  } else {
    return false;
  }
}

template <typename... Ts>
constexpr bool operator!=(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs) {
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return true;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  }
  if (lhs.index() == rhs.index()) {
    if (lhs.valueless_by_exception()) {
      return false;
    } else {
      auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) -> bool {
        if constexpr (std::is_same_v<T, U>) {
          return lhs != rhs;
        }
        return true;
      };
      return ct::visit(visitor, lhs, rhs);
    }
  } else {
    return true;
  }
}

template <typename... Ts>
constexpr bool operator<=(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs) {
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return true;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return true;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return false;
  }
  if (lhs.index() == rhs.index()) {
    auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) -> bool {
      if constexpr (std::is_same_v<T, U>) {
        return lhs <= rhs;
      }
      return false;
    };
    return ct::visit(visitor, lhs, rhs);

  } else {
    return lhs.index() <= rhs.index();
  }
}

template <typename... Ts>
constexpr bool operator>=(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs) {
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return true;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return false;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return true;
  }
  if (lhs.index() == rhs.index()) {
    auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) -> bool {
      if constexpr (std::is_same_v<T, U>) {
        return lhs >= rhs;
      }
      return false;
    };
    return ct::visit(visitor, lhs, rhs);

  } else {
    return lhs.index() >= rhs.index();
  }
}

template <typename... Ts>
std::common_comparison_category_t<std::compare_three_way_result_t<Ts>...>
operator<=>(const Variant<Ts...>& lhs, const Variant<Ts...>& rhs)
  requires ((std::three_way_comparable<Ts>) && ...)
{
  using ordering_category = std::common_comparison_category_t<std::compare_three_way_result_t<Ts>...>;
  if (lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return ordering_category::equivalent;
  } else if (lhs.valueless_by_exception() && !rhs.valueless_by_exception()) {
    return ordering_category::less;
  } else if (!lhs.valueless_by_exception() && rhs.valueless_by_exception()) {
    return ordering_category::greater;
  }
  if (lhs.index() == rhs.index()) {
    auto visitor = []<typename T, typename U>(const T& lhs, const U& rhs) {
      if constexpr (std::is_same_v<T, U>) {
        return lhs <=> rhs;
      } else {
        return ordering_category::equivalent;
      }
    };
    return ct::visit<ordering_category>(visitor, lhs, rhs);
  } else {
    return lhs.index() <=> rhs.index();
  }
}

} // namespace ct
