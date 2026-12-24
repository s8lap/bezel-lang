// fix #10633 (§14.2 / §14.1, v0.376): the §14.2 constraint refusal names the
// offending TYPE ARGUMENT with its own type arguments.
//
// §14.2 *Constraints* (v0.376): a derived-property constraint that a type
// argument does not satisfy is diagnosed "at the instantiation site naming
// the constraint, the offending type argument, and the structural reason".
// §14.1 *Instantiation and its site* (v0.376): "an instantiation is the
// constructed type obtained by substituting type arguments for its type
// parameters" — so `IComparable<Ord>` and `IComparable<string>` are two
// DIFFERENT instantiations, and the head name alone cannot say which one
// failed.
//
// THE DEFECT. The §14.2 refusal spelled the offending argument by its HEAD
// alone: `arg->headName()` — "type argument `IComparable` does not satisfy
// the constraint `where T: IComparable<T>` (§14.2)". The argument written was
// `IComparable<Ord>`.
//
// THREE ARMS, ONE DEFECT. The same file spells the offending argument head-
// only in the three §14.2 derived-property arms the issue names: the
// self-referential `IComparable` bound the standard library's own
// `SortedSet<T>` / `SortedDictionary<K, V>` use (§4.18 / §4.17), the
// `where T: class` bound of the owning collections (§2.16 / §4.2 / §4.13),
// and the `where T: sendable` bound (§30.14). All three now spell the
// argument WITH its type arguments, through the tree's ONE speller for a
// resolved reference (`spellTypeRefWithArgs` / `spellTypeArgsSuffix`,
// src/sema/TypeSpelling.hpp).
//
// Round 2 (the review's finding B): the speller the two arms share
// spelled an IMPORTED argument by its first written part — the MODULE — so
// the refusal named `Other2<int>`, a generic instantiation of a module and a
// type that does not exist in the program. The row below is red without that
// fix.
//
// Round 2 (the review's finding D): the same speller dropped the argument's
// NULLABILITY, so the refusal named `IComparable<Ord>` where the argument
// written was `IComparable<Ord>?` — §3.2 makes a nullable form a different
// type. The last row below is red without that fix.
//
// Every row below is red on the base.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

void expectRefused(const JitResult& r, const std::vector<const char*>& needles) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) {
            bool all = true;
            for (const char* n : needles)
                if (d.message.find(n) == std::string::npos) all = false;
            if (all) found = true;
        }
    if (!found) std::cout << diagnosticText(r);
    BEZEL_EXPECT_TRUE(found);
}

// A type argument that satisfies the self-referential `IComparable` bound is
// refused, and the refusal names the offending INSTANTIATION.
const char* const kSelfRef =
    "module M;\n"
    "class Ord: IComparable<Ord>\n"
    "  public V: int := 0;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  public method CompareTo(other: Ord): int return V - other.V; end CompareTo;\n"
    "end Ord;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new SortedSet<IComparable<Ord>>();\n"
    "    return b.Count;\n"
    "  end Main;\n"
    "end Program;\n";

// The SAME arm, a DIFFERENT instantiation — the row the head-only spelling
// could not tell from the one above.
const char* const kSelfRefOther =
    "module M;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new SortedSet<IComparable<string>>();\n"
    "    return b.Count;\n"
    "  end Main;\n"
    "end Program;\n";

// The same arm at the other collection of the pair (§4.17), whose bound is
// on the KEY parameter.
const char* const kSelfRefDict =
    "module M;\n"
    "class Ord: IComparable<Ord>\n"
    "  public V: int := 0;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  public method CompareTo(other: Ord): int return V - other.V; end CompareTo;\n"
    "end Ord;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new SortedDictionary<IComparable<Ord>, string>();\n"
    "    return b.Count;\n"
    "  end Main;\n"
    "end Program;\n";

// The `where T: class` arm (§2.16 `Shared<T>`'s class-only owning-generic
// restriction, §14.4): the offending argument is a generic RECORD.
const char* const kClassArm =
    "module M;\n"
    "public record Pair<A, B>(X: A, Y: B);\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var p := new Pair<int, string>(1, \"a\");\n"
    "    using var s := new Shared<Pair<int, string>>(p);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `where T: sendable` arm (§30.14): the offending argument is a generic
// CLASS that is neither `sealed` nor `closed`.
const char* const kSendableArm =
    "module M;\n"
    "public class Box<T>\n"
    "  public V: T := default(T);\n"
    "  public constructor(v: T) V := v; end constructor;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c := new Channel<Box<int>>();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same arm, a NULLABLE argument: `IComparable<Ord>?` is a DIFFERENT
// type from `IComparable<Ord>` (§3.2), so the refusal names the nullable
// form — the type that was written.
const char* const kSelfRefNullable =
    "module M;\n"
    "class Ord: IComparable<Ord>\n"
    "  public V: int := 0;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  public method CompareTo(other: Ord): int return V - other.V; end CompareTo;\n"
    "end Ord;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new SortedSet<IComparable<Ord>?>();\n"
    "    return b.Count;\n"
    "  end Main;\n"
    "end Program;\n";

// The IMPORTED argument: the refusal names the argument's OWN type — the
// imported class with its type arguments — and not the MODULE it came from.
// `Other2` is a module, not a type: `Other2<int>` is a type that does not
// exist in the program.
const char* const kOtherModule =
    "module Other2;\n"
    "public class Box<T>\n"
    "  public V: T;\n"
    "  public constructor(v: T) V := v; end constructor;\n"
    "end Box;\n";

const char* const kImportedArm =
    "module M;\n"
    "import Other2;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c := new Channel<Other2.Box<int>>();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// An ALIAS of an IMPORTED generic: the refusal names the type the alias
// EXPANDS to (§27.8 — a type alias is a pure synonym), and that expansion is
// an IMPORTED type, so it keeps the module qualifier that says which type it
// is. `Other2<int>` — a generic instantiation of a module — is not a type in
// the program at all.
const char* const kAliasOfImported =
    "module M;\n"
    "import Other2;\n"
    "type LocalAlias := Other2.Box<int>;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var c := new Channel<LocalAlias>();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The self-referential arm: the offending argument is named WITH its type
// arguments.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           the_self_referential_arm_names_the_offending_instantiation_spec_14_2) {
    expectRefused(runAot(kSelfRef),
                  {"type argument `IComparable<Ord>`",
                   "does not satisfy the constraint", "14.2"});
}

// The same arm, a different instantiation: the two rows are told apart by
// the spelling alone.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           two_instantiations_are_told_apart_by_the_spelling_spec_14_1) {
    expectRefused(runAot(kSelfRefOther),
                  {"type argument `IComparable<string>`",
                   "does not satisfy the constraint", "14.2"});
}

// The same arm at the dictionary's key parameter.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           the_dictionary_arm_names_the_offending_instantiation_spec_14_2) {
    expectRefused(runAot(kSelfRefDict),
                  {"type argument `IComparable<Ord>`",
                   "does not satisfy the constraint `where K: IComparable<K>`",
                   "14.2"});
}

// The `where T: class` arm: the offending argument is named with its type
// arguments too.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           the_class_arm_names_the_offending_instantiation_spec_14_2) {
    expectRefused(runAot(kClassArm),
                  {"type argument `Pair<int, string>`",
                   "does not satisfy the constraint `where T: class`", "14.2"});
}

// The `where T: sendable` arm: the offending argument is named with its
// type arguments too.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           the_sendable_arm_names_the_offending_instantiation_spec_14_2) {
    expectRefused(runAot(kSendableArm),
                  {"type argument `Box<int>`",
                   "does not satisfy the constraint `where T: sendable`", "14.2"});
}

// The SAME arm with an IMPORTED argument: the refusal names the argument's
// OWN type — `Other2.Box<int>`, the imported class with its type arguments.
// The head alone is not the type: the first written part of an imported name
// is the MODULE, and `Other2<int>` — a generic instantiation of a module —
// is a type that does not exist in the program.
//
// RED on the base: the base spelled the argument `Other2<int>`.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           an_imported_argument_is_named_by_its_own_type_spec_14_1) {
    auto r = runAotModules({{"Other2", kOtherModule}, {"M", kImportedArm}},
                           "M");
    expectRefused(r,
                  {"type argument `Other2.Box<int>`",
                   "does not satisfy the constraint `where T: sendable`",
                   "14.2"});
}

// The same arm with an ALIAS of an IMPORTED generic: the refusal names the
// type the alias EXPANDS to (§27.8 — a type alias is a pure synonym, and the
// alias's own name says nothing of the type the constraint is about), and
// that expansion is an IMPORTED type, so it keeps its module qualifier.
//
// RED on the base and on the round-2 tip: both spelled the argument
// `Other2<int>` — the MODULE with the expansion's argument list glued on, a
// generic instantiation of a module, a type that does not exist in the
// program.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           an_alias_of_an_imported_generic_is_named_by_its_expansion_spec_27_8) {
    auto r = runAotModules({{"Other2", kOtherModule}, {"M", kAliasOfImported}},
                           "M");
    expectRefused(r,
                  {"type argument `Other2.Box<int>`",
                   "does not satisfy the constraint `where T: sendable`",
                   "14.2"});
}

// The NULLABLE argument: the refusal keeps the `?` — a nullable form is a
// DIFFERENT type from its non-nullable form (§3.2), so the named type must
// be the type that was written.
//
// RED on the base (and on the round-1 tip): the `?` was dropped, so the
// message named `IComparable<Ord>` where the argument written was
// `IComparable<Ord>?`.
BEZEL_TEST(diagnostic_constraint_type_argument_10633,
           a_nullable_argument_keeps_its_marker_spec_3_2) {
    expectRefused(runAot(kSelfRefNullable),
                  {"type argument `IComparable<Ord>?`",
                   "does not satisfy the constraint", "14.2"});
}

