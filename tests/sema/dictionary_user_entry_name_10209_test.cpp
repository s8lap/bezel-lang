// Spec-derived regression test for issue #10209 — a USER-declared
// `record DictionaryEntry<A, B>` passed to the one-argument `Dictionary.Add`
// was ADMITTED by sema (#10196 typed the position against the receiver's
// element type, and the declaration-less target arms match by head NAME).
//
// stdlib §4.8 (v0.361): `Add(key: K, value: V)` takes TWO parameters and the
// entry-shaped `Add(item)` takes the BUILT-IN `DictionaryEntry<K, V>`. A user
// type that happens to share the name is a different type; §5.1's closed
// implicit-conversion table has no row converting it to the built-in record,
// so the call is a compile error in sema, not a codegen fallback (#2457).
//
// The second row pins the explanatory reason of a MISMATCHED built-in entry at
// the one-argument `Add` over a primitive key (stdlib §4.8; §5.1 has no
// record-to-primitive row), which #10196 dropped.
//
// Cite: spec §5.1, stdlib §4.8, v0.361.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "support/sema_support.hpp"
#include "test_harness.hpp"

namespace {

std::vector<std::string> errorMessages(const bezel::test::SemaResult& r) {
    std::vector<std::string> out;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) out.push_back(d.message);
    return out;
}

}  // namespace

BEZEL_TEST(sema_dictionary_user_entry_name_10209,
           a_user_record_named_dictionaryentry_is_refused_by_one_arg_add_5_1) {
    auto r = bezel::test::parseAndTypecheckGated(
        "module M; "
        "public record DictionaryEntry<A, B>(Key: A, Value: B); "
        "class C "
        "  public static method Main(): int "
        "    var d := new Dictionary<int, int>(); "
        "    var u := new DictionaryEntry<int, int>(1, 2); "
        "    d.Add(u); "
        "    return 0; "
        "  end Main; "
        "end C;");
    auto errors = errorMessages(r);
    BEZEL_EXPECT_EQ(errors.size(), std::size_t(1));
    if (errors.size() == 1)
        BEZEL_EXPECT_TRUE(
            errors[0] ==
            "the argument to `Dictionary<T>.Add` has a type that is not "
            "implicitly convertible to the target type (\xC2\xA7""5.1)");
}

BEZEL_TEST(sema_dictionary_user_entry_name_10209,
           a_mismatched_entry_at_one_arg_add_keeps_its_reason_5_1) {
    auto r = bezel::test::parseAndTypecheckGated(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var s := new Dictionary<int, int>(); s.Add(1, 2); "
        "    var d := new Dictionary<int, string>(); "
        "    for var e in s do d.Add(e); end for; "
        "    return 0; "
        "  end Main; "
        "end C;");
    auto errors = errorMessages(r);
    BEZEL_EXPECT_EQ(errors.size(), std::size_t(1));
    if (errors.size() == 1)
        BEZEL_EXPECT_TRUE(errors[0].find("read the entry's `.Key` or "
                                         "`.Value` instead") !=
                          std::string::npos);
}
