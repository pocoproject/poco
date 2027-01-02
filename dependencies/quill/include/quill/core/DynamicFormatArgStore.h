/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#ifndef QUILL_MODULE
  #include <memory>
  #include <string>
  #include <string_view>
  #include <type_traits>
  #include <vector>
#endif

#include "quill/bundled/fmt/base.h"
#include "quill/core/Attributes.h"

QUILL_BEGIN_NAMESPACE

namespace detail
{
/** Tells how to make a type printable, in place of the errors of {fmt} */
template <typename T>
constexpr bool assert_formattable()
{
  constexpr bool is_formattable = fmtquill::is_formattable<T>::value;

  static_assert(
    is_formattable,
    "\n"
    "+------------------------------------------------------------------------------+\n"
    "|                       Missing Formatter for Type 'T'                         |\n"
    "+------------------------------------------------------------------------------+\n"
    "\n"
    "The compiler shows the type as 'T', e.g. [with T = Color]. If it is, or contains:\n"
    "1. An enum: define format_as() next to it to log its name or its number, e.g.\n"
    "   inline int format_as(Color color) { return static_cast<int>(color); }\n"
    "   or cast the value to a number in the log statement.\n"
    "2. A type of your own: specialize fmtquill::formatter or define format_as() for it.\n"
    "\n"
    "For more information see https://quillcpp.readthedocs.io/en/latest/recipes.html\n");

  return is_formattable;
}

// The nodes are not nested in DynamicArgList: nvcc 12 makes GCC warn with -Wall ("declared with
// greater visibility than the type of its field") when a class template nested in a class is
// instantiated with a type from an anonymous namespace
struct DynamicArgListNode
{
  virtual ~DynamicArgListNode() = default;
  std::unique_ptr<DynamicArgListNode> next;
};

template <typename T>
struct DynamicArgListTypedNode : DynamicArgListNode
{
  // Nodes stay in place. Without this declaration nvcc 12.0 checks an implicit move
  // of std::pair of copy-only elements and rejects it with libstdc++ 12 in C++20.
  DynamicArgListTypedNode(DynamicArgListTypedNode const&) = delete;

  template <typename Arg>
  explicit DynamicArgListTypedNode(Arg&& arg) : value(_construct(static_cast<Arg&&>(arg)))
  {
  }

private:
  template <typename Arg>
  static T _construct(Arg&& arg)
  {
    if constexpr (std::is_move_constructible<T>::value)
    {
      return T(static_cast<Arg&&>(arg));
    }
    else
    {
      // For copy-only types: arg is a named rvalue reference, which is an lvalue expression.
      // This lvalue can bind to const T& (the copy constructor parameter), resulting in a copy.
      return T(arg);
    }
  }

public:
  T value;
};

class DynamicArgList
{
  std::unique_ptr<DynamicArgListNode> _head;

public:
  template <typename T, typename Arg>
  T& push(Arg&& arg)
  {
    auto new_node =
      std::unique_ptr<DynamicArgListTypedNode<T>>(new DynamicArgListTypedNode<T>(static_cast<Arg&&>(arg)));
    T& value = new_node->value;
    new_node->next = static_cast<std::unique_ptr<DynamicArgListNode>&&>(_head);
    _head = static_cast<std::unique_ptr<DynamicArgListTypedNode<T>>&&>(new_node);
    return value;
  }
};
} // namespace detail

QUILL_BEGIN_EXPORT

/**
 * Similar to fmt::dynamic_arg_store but better suited to our needs
 * e.g. does not include ``<functional>`` and requires less space
 */
class DynamicFormatArgStore
{
private:
  // Storage of basic_format_arg must be contiguous.
  std::vector<fmtquill::basic_format_arg<fmtquill::format_context>> _data;

  // Storage of arguments not fitting into basic_format_arg must grow
  // without relocation because items in data_ refer to it.
  detail::DynamicArgList _dynamic_arg_list;

  /** An object of defer_destruction() */
  struct QueuedObject
  {
    void* object;
    void (*destroy)(void*);
  };

  std::vector<QueuedObject> _queued_objects;
  bool _has_string_related_type{false};
  bool _has_custom_type{false};

  template <typename T>
  void emplace_arg(T&& arg)
  {
    if constexpr (detail::assert_formattable<std::remove_reference_t<T>>())
    {
      _data.emplace_back(static_cast<T&&>(arg));
    }
  }

public:
  DynamicFormatArgStore() = default;

  QUILL_NODISCARD int size() const { return static_cast<int>(_data.size()); }

  QUILL_NODISCARD fmtquill::basic_format_arg<fmtquill::format_context> const* data() const
  {
    return _data.data();
  }

  /**
    Adds an argument for later passing to a formatting function.

    **Example**::

      quill::DynamicFormatArgStore store;
      store.push_back(42);
      store.push_back("abc");
      store.push_back(1.5f);
      std::string result = fmtquill::vformat(
        "{} and {} and {}", fmtquill::basic_format_args<fmtquill::format_context>{store.data(), store.size()});
  */
  template <typename T>
  void push_back(T&& arg)
  {
    _push_back<false>(static_cast<T&&>(arg));
  }

  /**
   * Leaves the destruction of an object to clear(). The decoder of an argument that lives in the
   * frontend queue calls this instead of destroying the object, which is formatted where it is.
   */
  template <typename T>
  void defer_destruction(T* object)
  {
    _queued_objects.push_back(
      QueuedObject{object, [](void* queued_object) { static_cast<T*>(queued_object)->~T(); }});
  }

  /**
   * Adds an argument that lives in the frontend queue, where it stays alive until clear(). The
   * store refers to the object or keeps the std::string or value it is formatted through.
   */
  template <typename T>
  void push_back_queued(T& object)
  {
    if constexpr (std::is_convertible_v<T*, std::string const*>)
    {
      // Copy the string base, as moving it out would change what the object's destructor sees
      _push_back<true>(object);
    }
    else
    {
      // Preserve the value category used to invoke an application-defined conversion.
      _push_back<true>(static_cast<T&&>(object));
    }
  }

  /**
   * Erase all elements from the store and destroy the objects of defer_destruction(), as the
   * backend does after each record
   */
  void clear()
  {
    _data.clear();
    _dynamic_arg_list = detail::DynamicArgList{};

    if (QUILL_UNLIKELY(!_queued_objects.empty()))
    {
      _destroy_queued_objects();
    }

    _has_string_related_type = false;
    _has_custom_type = false;
  }

  QUILL_NODISCARD bool has_string_related_type() const noexcept { return _has_string_related_type; }

  /**
   * @return true if an argument is formatted by a fmtquill::formatter specialization. Unlike the
   * formatting of a built-in type, it can depend on the other arguments, which the formatter
   * reads through its format context.
   */
  QUILL_NODISCARD bool has_custom_type() const noexcept { return _has_custom_type; }

private:
  /** true if an argument of type T is formatted by its own fmtquill::formatter specialization */
  template <typename T>
  static constexpr bool _has_user_formatter =
    (fmtquill::detail::mapped_type_constant<T, typename fmtquill::format_context::char_type>::value ==
     fmtquill::detail::type::custom_type) &&
    fmtquill::is_formattable<T, typename fmtquill::format_context::char_type>::value;

  /** @tparam TIsQueued true for an argument of push_back_queued() */
  template <bool TIsQueued, typename T>
  void _push_back(T&& arg)
  {
    using char_type = typename fmtquill::format_context::char_type;
    using bare_type = std::remove_cv_t<std::remove_reference_t<T>>;
    constexpr auto mapped_type = fmtquill::detail::mapped_type_constant<bare_type, char_type>::value;
    // A type with its own formatter is stored as itself even when it also converts to std::string,
    // otherwise the conversion would replace the user formatter (or throw, e.g. nlohmann::json).
    // A type without a formatter is still formatted through its conversion to std::string
    // C-string codecs must supply a non-null pointer when the store copies it into std::string.
    constexpr bool store_as_std_string =
      !_has_user_formatter<bare_type> && std::is_convertible_v<bare_type, std::string>;
    using stored_type = std::conditional_t<store_as_std_string, std::string, bare_type>;

    constexpr bool is_string_view = std::is_same_v<bare_type, std::string_view> ||
      std::is_same_v<bare_type, fmtquill::string_view>;
    constexpr bool is_string_or_custom = (mapped_type == fmtquill::detail::type::cstring_type) ||
      (mapped_type == fmtquill::detail::type::string_type) ||
      (mapped_type == fmtquill::detail::type::custom_type);

    // A format argument refers to a string or a custom type, so the store keeps it alive. A string
    // view is stored as it is: the caller keeps the memory it refers to alive
    constexpr bool needs_storage = !is_string_view && is_string_or_custom;

    if constexpr (needs_storage)
    {
      if constexpr (TIsQueued && !store_as_std_string)
      {
        // The argument stays alive until clear(), so the store refers to it instead of copying it
        emplace_arg(arg);
      }
      else
      {
        emplace_arg(_dynamic_arg_list.push<stored_type>(static_cast<T&&>(arg)));
      }
    }
    else
    {
      emplace_arg(static_cast<T&&>(arg));
    }

    if constexpr (is_string_view || is_string_or_custom || (mapped_type == fmtquill::detail::type::char_type))
    {
      _has_string_related_type = true;
    }

    if constexpr (_has_user_formatter<bare_type>)
    {
      _has_custom_type = true;
    }
  }

  /** Kept out of clear(), which runs for every record */
  QUILL_ATTRIBUTE_COLD void _destroy_queued_objects() noexcept
  {
    for (QueuedObject const& queued_object : _queued_objects)
    {
      queued_object.destroy(queued_object.object);
    }

    _queued_objects.clear();
  }
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
