// fix #11328 (§14.4 / stdlib §4.2, v0.376): the owning-collection element
// restriction must reject EVERY built-in VALUE type — including the stdlib
// RECORDS the compiler's value-builtin set does not name — and must NOT
// reject a TYPE PARAMETER or a USER CLASS that carries a built-in's name.
//
// §14.4 (v0.376) "Class-only restriction on owning generics": the owning
// types "restrict their element type T to class and interface types. Value
// types are rejected at the instantiation site." A stdlib `public record`
// is a value type (§3.2) with no disposal obligation, so:
//
//   * `DictionaryEntry<K, V>` (stdlib §4.8) — `public record
//     DictionaryEntry<K, V>(Key: K, Value: V);`
//   * `ExceptionInfo` (spec §31.4) — `public record ExceptionInfo(...)`
//   * `JsonOptions` (stdlib §2.15) — `public record JsonOptions(...)`
//   * `Ptr<T>` (stdlib §10.5) — a "compiler-intrinsic value record"
//
// were all ADMITTED as an owning collection's element type. The two
// exclusions the fix must not break:
//
//   * §27.8 (v0.355) / #8213 — a spelling the resolver bound to a TYPE
//     PARAMETER is that parameter, whatever its NAME says (`class
//     Box<Guid>` binds `Guid` to the type's own parameter);
//   * §2.2 — a USER declaration wins the bare name, so a user class named
//     `DictionaryEntry` is a class and is admissible.
//
// The admitting half of both exclusions is a CORPUS CANDIDATE, not a gtest
// row (lane contract item 7: a program that is green on both arms is not a
// gtest row) — see `corpus-candidates/` in the lane's probe directory:
// `admit_type_parameter_named_guid.bzl`, `admit_type_parameter_named_
// dictionary_entry.bzl`, `admit_type_parameter_named_ptr.bzl`,
// `admit_user_class_named_dictionary_entry.bzl`,
// `admit_borrowing_array_of_value_record.bzl`,
// `admit_owning_buffer_of_value_record.bzl`, `admit_span_of_value_record.bzl`.
// The chain that carries a builtin-named parameter is pinned HERE, because
// on the pre-fix base it silently lost the inner instantiation's check.
//
// Spec: §14.4 (v0.376); stdlib §4.2 / §4.8 / §2.15 / §10.5; spec §31.4;
//       §27.8 (v0.355); §2.2; §3.6 rule 2.
// Related: #1327 (the original owning-element check), #1463 (the
//           value-builtin set), #4393 (the runtime `Type` row), #11328.

#include "support/sema_support.hpp"
#include "test_harness.hpp"

#include "sema/TypeResolution.hpp"

namespace {

bezel::test::SemaResult parseSemaAll(std::string_view src) {
    return bezel::test::parseAndResolveGated(src);
}

// True iff a diagnostic is the §4.2/§14.4 owning-collection element rejection.
bool hasOwningElementError(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("requires a class or interface element type") !=
            std::string::npos) {
            return true;
        }
    }
    return false;
}

// The §3.6-rule-2 (per-instantiation) wording of the same rejection: the
// diagnostic lands at the INSTANTIATION and names the type argument that is
// bound to the offending type. The declaration-site wording is "a
// value-type builtin" / "a record (value type)"; the instantiation-site
// wording says the binding "is bound to" that type.
bool hasInstantiationSiteRejection(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("requires a class or interface element type") !=
                std::string::npos &&
            d.message.find("is bound to") != std::string::npos) {
            return true;
        }
    }
    return false;
}

// A fixture with the imports a stdlib collection type needs.
std::string wrap(const std::string& body, const std::string& imports = "") {
    return std::string(
        "module M; "
        "import System; ") +
        imports +
        "class Foo public n: int := 0; end Foo; "
        "interface IFoo method F(): int; end IFoo; "
        "class C public static method Main(): int " + body +
        " return 0; end Main; end C;";
}

}  // namespace

// =============================================================================
// REJECTED — the stdlib VALUE RECORDS the owning-element check missed.
// =============================================================================

// §14.4 / stdlib §4.8: `DictionaryEntry<K, V>` is a `public record` — a
// value type — so it cannot be an owning collection's element.
BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_in_owning_array_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningArray<DictionaryEntry<int, int>> := [];",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4: the same value record is refused by every other owning collection
// of the family (stdlib §4.2).
BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_in_owning_set_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningSet<DictionaryEntry<int, int>> := [];",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_in_owning_stack_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningStack<DictionaryEntry<int, int>> := [];",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_in_owning_queue_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningQueue<DictionaryEntry<int, int>> := [];",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_in_owning_linked_list_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningLinkedList<DictionaryEntry<int, int>> := [];",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4 / stdlib §4.9: `OwningDictionary<K, V>` owns its VALUE slot (slot 1)
// — the key slot is borrowed by design — so the value record is refused.
BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_as_owning_dictionary_value_rejected) {
    auto r = parseSemaAll(wrap(
        "using var d: OwningDictionary<int, DictionaryEntry<int, int>> := "
        "new OwningDictionary<int, DictionaryEntry<int, int>>();",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4: `OwningTask<T>` is one of the owning generics the class-only
// restriction names, so a value record is refused as its result type.
BEZEL_TEST(owning_collection_value_record_element_11328,
           dictionary_entry_in_owning_task_rejected) {
    auto r = parseSemaAll(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "class C "
        "  public method M(t: OwningTask<DictionaryEntry<int, int>>): void "
        "  end M; "
        "end C;");
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4 / stdlib §10.5: `Ptr<T>` is a "compiler-intrinsic value record".
BEZEL_TEST(owning_collection_value_record_element_11328,
           ptr_in_owning_array_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningArray<Ptr<byte>> := [];",
        "import System.Interop; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4 / spec §31.4: `ExceptionInfo` is a `public record`.
BEZEL_TEST(owning_collection_value_record_element_11328,
           exception_info_in_owning_array_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningArray<ExceptionInfo> := [];"));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4 / stdlib §2.15: `JsonOptions` is a `public record`.
BEZEL_TEST(owning_collection_value_record_element_11328,
           json_options_in_owning_array_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningArray<JsonOptions> := [];",
        "import System.Serialization; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4: the QUALIFIED spelling of the same built-in names the same type
// (§2.3 — `System.Collections.Generic.DictionaryEntry` is the module-
// qualified form of the always-available `DictionaryEntry`), so it is
// refused too.
BEZEL_TEST(owning_collection_value_record_element_11328,
           qualified_dictionary_entry_in_owning_array_rejected) {
    auto r = parseSemaAll(wrap(
        "using var a: OwningArray<System.Collections.Generic.DictionaryEntry"
        "<int, int>> := [];",
        "import System.Collections.Generic; "));
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// §14.4: a type ALIAS of the record is transparent (§27.8), so the alias
// names the same value type and is refused too.
BEZEL_TEST(owning_collection_value_record_element_11328,
           aliased_dictionary_entry_in_owning_array_rejected) {
    auto r = parseSemaAll(
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "type DE := DictionaryEntry<int, int>; "
        "class C public static method Main(): int "
        "  using var a: OwningArray<DE> := []; "
        "  return 0; "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
}

// =============================================================================
// THE EXCLUSIONS — a type parameter that carries a built-in's name is NOT
// that built-in, and the CHAIN that carries it must survive.
// =============================================================================

// §27.8 (v0.355) / #8213 + §3.6 rule 2: the same shape ONE LEVEL DEEP —
// `Inner<Guid>` holds the owning collection and `Outer<Guid>` instantiates
// it — is decided at the OUTER instantiation, so the inner instantiation
// `Outer<int>` (which binds the element type to a primitive) is refused at
// the instantiation site.
//
// The chain must survive a parameter that carries a built-in's name. On the
// pre-fix base the chain BROKE there: the shared "is this binding itself a
// type parameter?" predicate decided it by NAME, and a name that is also a
// built-in's name (`Guid`) was excluded, so the obligation was never re-keyed
// to the outer parameter and the inner instantiation was never checked —
// `Outer<int>` compiled clean with an INT element in an owned slot, the
// #2713 use-after-free shape.
//
// The ADMITTING half of this shape — `Outer<Widget>` binding the parameter
// to a class — is a corpus candidate, not a gtest row (lane contract item 7:
// a program that is green on both arms is not a gtest row).
BEZEL_TEST(owning_collection_value_record_element_11328,
           chained_type_parameter_named_guid_rejected_at_instantiation) {
    auto r = parseSemaAll(
        "module M; "
        "import System; "
        "class Inner<Guid> "
        "  public owned items: OwningArray<Guid> := new OwningArray<Guid>(); "
        "end Inner; "
        "class Outer<Guid> "
        "  public owned inner: Inner<Guid> := new Inner<Guid>(); "
        "end Outer; "
        "class C public static method Main(): int "
        "  using var o := new Outer<int>(); "
        "  return 0; "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(hasOwningElementError(r));
    BEZEL_EXPECT_TRUE(hasInstantiationSiteRejection(r));
}
