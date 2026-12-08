# C++ code style

These conventions come from SkelCrunch and apply to first-party C and C++ files
in Fragmentoy. Use English for source comments, documentation, and task
specifications written for agents. Fragmentoy uses C++20.

## Formatting and declarations

- Name all subdirectories of `src/` in PascalCase, at every level of nesting.
  Keep the names of directories outside `src/` unchanged.
- Use the root namespace `Ftoy` followed by the directory path relative to `src/`, including capitalization.
  For example, `src/Ui/` uses `Ftoy::Ui` and `src/Ui/Widgets/` uses `Ftoy::Ui::Widgets`.
- Treat acronyms and initialisms as ordinary words when naming directories and namespaces:
  use `Ui`, `Mcp` and `Gpu`, not `UI`, `MCP` or `GPU`.
- Write all comments in first-party code in English.
- Use Allman braces. Do not indent namespace contents.
- Keep pointers and references attached to their types (`Type*`, `Type&`).
- Prefer `using` over `typedef`.
- Prefer fixed-width integer types from `<cstdint>` over built-in integer types.
- Declare every C++ enumeration as an `enum class` with an explicitly specified fixed-width integral underlying type
  (for example, `uint8_t` from `<cstdint>`). Choose the type according to the required value range.
- Assign an explicit numeric value to every enumerator, including sentinel values such as `Count`.
  Never rely on implicit enumerator numbering.
- Define each enumeration at namespace scope in its own small, self-contained header named after the enumeration
  (`SourceId.h`, `ChannelSource.h`, etc.). Include only the dependencies required by the enumeration itself.
  Do not nest enumerations in classes or structs, or define them in larger subsystem headers. Consumers that need
  only the enumeration must include its dedicated header directly.
- Use PascalCase for enumeration types and enumerators, and place each enumerator on its own line. For example:

  ```cpp
  // SourceId.h
  #pragma once

  #include <cstdint>


  namespace Ftoy::Project
  {
  enum class SourceId : uint8_t
  {
      Image = 0,
      BufferA = 1,
      BufferB = 2,
      BufferC = 3,
      BufferD = 4,
      Common = 5,
      CubeA = 6,
      Sound = 7,
      Count = 8
  };
  }
  ```
- Do not write sprawling types with deeply nested templates. When a type can have a meaningful name, which is usually
  the case, introduce a `using` alias for it.
- When a named type is used by more than one header, put its `using` alias in a small dedicated header. Do not require
  consumers to include a large subsystem header solely to obtain that alias.
- Name all class and struct data members in camelCase, without a trailing underscore.
- Name data-member accessors `getName` and `setName`; do not use a bare data-member name for an accessor.
- Keep lines at or below 120 characters.
- When a function or method declaration or definition exceeds the line limit, put the opening parenthesis after the
  function name and place every parameter on its own continuation line. Do not wrap after an arbitrary parameter.
- Indent continuation lines by one additional indentation level relative to
  the statement they continue. Do not add spaces to align a continuation with
  an opening delimiter or an argument on the preceding line.
- Preserve an include order when it is required for correct compilation. Do
  not reorder such includes.
- Otherwise, order includes in four groups: C++ standard library, operating-system headers, third-party headers,
  then first-party headers. Separate adjacent groups with one blank line, and sort includes lexicographically within
  each group. Operating-system headers include platform APIs such as `windows.h` and `sys/proc.h`.
- In a `.cpp` file that implements a class or function declared in a paired header, include that header in a final,
  separate group below every other include group. Use a quoted filename-only include, such as `#include "Loader.h"`,
  because the implementation and its header reside in the same directory.
- For first-party types, always include the defining header instead of using forward declarations. This keeps
  dependencies explicit and helps preserve correct incremental builds.
- Define each class in its matching header (`Foo.hpp`). Initialize class constants in the class definition when
  possible, using `static constexpr` for compile-time constants.
- Declare constructors callable with a single argument `explicit`, except for copy and move constructors or when
  implicit conversion is an intentional part of the type's contract.
- Define all member functions, including trivial ones, in the matching `Foo.cpp`. Keep a definition in the header
  when required by C++ or to preserve the declaration's semantics, such as a template definition that must be visible
  at the point of instantiation or a special member function that must be defaulted on its first declaration.
- Do not use a class solely as a namespace. If a class has no instance state,
  identity, lifetime, or invariants and its entire public interface could be
  static, expose the operations as namespace-level free functions instead. A
  single operation must be a single free function declared in the feature's
  existing header; possible future state is not a reason to introduce a class.
- Avoid redundant namespace qualifiers when the declaration is already inside
  that namespace.
- Avoid function argument names that shadow class data members.
- Leave two blank lines after an include block.
- Separate declarations and out-of-class definitions in `.cpp` files with one
  blank line.
- Always write function definitions over multiple lines, including trivial
  accessors. For example:

  ```cpp
  GLFWwindow* Window::getHandle() const
  {
      return window;
  }
  ```

- Use early returns for simple guard conditions. A single simple control
  statement may omit braces when the formatter keeps it readable.
- In a return statement, use a braced initializer list instead of repeating the function's return type when possible.
- Keep every parameter name identical between a declaration and its
  out-of-class definition (for example, `VkExtent2D extent` in both the
  header and the `.cpp` file).
- For translation-unit-local linkage, use `static` rather than an anonymous
  namespace.
- If a private static member function has no reason to be a member, define it as a translation-unit-local `static`
  free function in the class's `.cpp`, above all member function definitions. Keep it as a member if it needs access
  to a private static class constant or a private static member function that itself needs to remain a member.
  If a chain of helpers can all be free functions, move the whole chain out of the class.
- Keep the scope of local variables as narrow as possible. Declare each variable
  in the innermost scope that contains all of its uses, as close to its first use
  as possible.
- Declare local variables `const` unless they are reassigned or mutated. Do
  not add top-level `const` to pass-by-value parameters in function or method
  declarations; retain `const` there when it qualifies a pointer or reference.
  In a definition, declare each pass-by-value parameter `const` whenever its
  value is not modified by the function body.
- For input parameters, pass cheaply copied types (normally at most two or
  three words) by value and heavier types by `const&`. Pass a heavy type by
  `X&&` only when the function unconditionally consumes it, and `std::move`s
  it to its destination. When a function needs an owned, modifiable local copy
  or stores a single input parameter, passing by value and `std::move`ing it to
  the local destination is allowed when the simpler interface justifies the
  extra cheap move; do not use this pattern for read-only input.
- Declare local variables with `auto` almost always; use an explicit type only
  when it materially improves clarity or is required by the expression.
- Use `std::ranges` algorithms wherever the standard library provides a suitable equivalent.
- Prefer `emplace_back` over `push_back` when adding elements to a container.
- Prefer `constexpr` for variables whose values can be evaluated at compile
  time.
- Before every pointer dereference, place an `assert` immediately before it
  confirming that the pointer is not `nullptr`, unless it was explicitly
  checked with `if (pointer != nullptr)` beforehand. This includes pointers to
  `std::vector` elements.
- Declare member functions `const` whenever they do not modify the observable
  state of their class.
- Mark every non-static `const` member function that returns a value with
  `[[nodiscard]]`.
- Format aggregate and designated initializers manually: put a space before the
  opening `{`, put each field on its own line with one indentation level, and
  put the closing `};` on its own line. Do not align fields with the first
  field.

## Verification

Run `git diff --check` and request CLion `get_file_problems` inspections for
each changed first-party C or C++ file when available. Resolve findings that
fit the task and these conventions. Preserve vendor sources and build
settings unless the task calls for a change.
