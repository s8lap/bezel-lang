// Regression tests for #11040: a property of an imported generic class, used
// through a type parameter bounded by that class (`x: T where T: Base<long>`).
//
// §2.8.2 clause 2 (v0.366): an external instantiation "behaves identically to a
// same-module instantiation", or the import is rejected "with a diagnostic
// naming the shape". §14.2: the body may use the members of the bound. §2.8.3
// rule 4: the exporter compiles one accessor for each property, for an `int`
// argument.
//
// The importer therefore rebuilds the body of each property and lowers it at the
// bound's instantiation. An indexer or an abstract property in the same class
// made it drop the bodies of all of them. The read then used the exporter's
// accessor and printed the low half of a `long`, or a pointer.
//
// A body that the importer cannot rebuild (it names another class of the
// defining module) and an auto-property are still read through the exporter's
// accessor. The exporter records for each accessor whether its code uses the
// type parameter and which members of the object it touches. The importer uses
// the accessor only where that record fits the instantiation, and refuses the
// read otherwise.

#include <cstdlib>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// `Base<W>`: the field `V: W`, `members`, and a constructor that stores its
// argument in `V` and then runs `init`.
std::string baseClass(const std::string& members, const std::string& init = "") {
    return "public class Base<W>\n  public V: W;\n" + members +
           "  public constructor(v: W)\n    this.V := v;\n" + init +
           "  end constructor;\nend Base;\n";
}

// `G.L<T>(x: T): string where T: Base<argument>` with the body `body`.
std::string user(const std::string& argument, const std::string& body) {
    return "public class G\n"
           "  public static method L<T>(x: T): string where T: Base<" + argument +
           ">\n" + body + "  end L;\nend G;\n";
}

std::string reader(const std::string& argument, const std::string& expr) {
    return user(argument, "    return $\"{" + expr + "}\";\n");
}

const char* const kDerivedOfLong =
    "public class D: Base<long>\n"
    "  public constructor(v: long) base(v); end constructor;\n"
    "end D;\n";

std::vector<bezel::test::ModuleSource> modules(const std::string& lib,
                                               const std::string& object,
                                               const std::string& appTypes = "",
                                               const std::string& printed = "G.L(x)") {
    return {{"Lib", "module Lib;\n" + lib},
            {"App", "module App;\nimport Lib;\n" + appTypes +
                        "public class Program\n"
                        "  public static method Main(): int\n"
                        "    using var x := new " + object + ";\n"
                        "    Console.WriteLine(" + printed + ");\n"
                        "    return 0;\n"
                        "  end Main;\n"
                        "end Program;\n"}};
}

void expectOutput(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out + "\n");
}

// The call `G.L(x)`, on line 6 of the importer, is refused, and the message names
// `property` of the class `owner`.
void expectRefusedAtTheCall(const JitResult& r, const std::string& property,
                            const std::string& owner = "Base") {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (":6:23: the body of the imported method called here uses the property `" +
            property + "` of the generic class `" + owner + "` through a bound")
               .c_str()));
}

// `Base<W>` without a member whose size depends on `W`: the elements of
// `Items` are the only use of `W`. `P` names `Util`, so the importer cannot
// rebuild its body.
std::string itemsClass(const std::string& members) {
    return "public class Util\n"
           "  public static method S(x: string): string => $\"<{x}>\";\n"
           "end Util;\n"
           "public class Base<W>\n"
           "  public owned Items: Array<W>;\n" + members +
           "  public constructor(v: W)\n"
           "    this.Items := new Array<W>();\n"
           "    this.Items.Add(v);\n"
           "  end constructor;\n"
           "end Base;\n";
}

const char* const kUsesTheTypeParameter =
    "that code uses the type parameter of `Base`";

const char* const kArrow = "  public property P: W => this.V;\n";
const char* const kIndexer = "  public property [i: int]: int get => i + 1; end;\n";
const char* const kLong = "Base<long>(7000000001L)";
const char* const kString = "Base<string>(\"q1\")";

// `Base<W>` with `Z` in front of `V`, so that no member moves at any argument,
// and `Util`, which the importer does not see into: a body that names it is
// not rebuilt.
std::string steadyClass(const std::string& members, const std::string& init = "",
                        const std::string& others = "") {
    return "public class Util\n"
           "  public static method F(x: int): int => x + 1;\n"
           "  public static method S(x: string): string => $\"<{x}>\";\n"
           "  public static method B(x: bool): string => $\"<{x}>\";\n"
           "end Util;\n" + others +
           "public class Base<W>\n"
           "  public Z: int;\n"
           "  public V: W;\n" + members +
           "  public constructor(v: W)\n"
           "    this.Z := 4;\n"
           "    this.V := v;\n" + init +
           "  end constructor;\n"
           "end Base;\n";
}

// `x.P` on line 6 of the importer is refused for the reason `why`.
void expectReadRefused(const JitResult& r, const char* why) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:26: this is the property `P` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, why));
}

const char* const kAsksWhatTheParameterIs =
    "that code asks what the type parameter of `Base` is";
const char* const kInt = "Base<int>(41)";
const char* const kRead = "$\"{x.P}\"";

}  // namespace

BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040, class_with_an_indexer) {
    expectOutput(runAotModules(modules(baseClass(std::string(kArrow) + kIndexer) +
                                           reader("long", "x.P"),
                                       kLong),
                               "App"),
                 "7000000001");
}

BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           class_with_an_abstract_property) {
    const std::string lib =
        "public abstract class Base<W>\n"
        "  public V: W;\n"
        "  public abstract readonly property A: int;\n" + std::string(kArrow) +
        "  public constructor(v: W) this.V := v; end constructor;\n"
        "end Base;\n"
        "public class D: Base<long>\n"
        "  public override property A: int => 6;\n"
        "  public constructor(v: long) base(v); end constructor;\n"
        "end D;\n" +
        reader("long", "x.P");
    expectOutput(runAotModules(modules(lib, "D(7000000001L)"), "App"),
                 "7000000001");
}

BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040, block_form_setter) {
    const std::string members =
        "  public Z: long;\n"
        "  public property Q: long get => this.Z; "
        "set => do this.Z := value; end; end;\n" + std::string(kIndexer);
    expectOutput(
        runAotModules(modules(baseClass(members) +
                                  user("long",
                                       "    x.Q := 7000000002L;\n"
                                       "    x.Q += 2L;\n"
                                       "    return $\"{x.Q} {x.V}\";\n"),
                              kLong),
                      "App"),
        "7000000004 7000000001");
}

// The re-parsed body had no type for a member of the bound: it formatted the
// character as a number, and could not use the record at all.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040, type_of_the_property) {
    expectOutput(runAotModules(modules(baseClass(kArrow) + reader("char", "x.P"),
                                       "Base<char>('q')"),
                               "App"),
                 "q");
}

BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           record_field_of_a_non_generic_bound) {
    const std::string lib =
        "public record Pt(X: int, Y: int);\n"
        "public class Base\n"
        "  public R: Pt;\n"
        "  public constructor() this.R := new Pt(3, 4); end constructor;\n"
        "end Base;\n"
        "public class G\n"
        "  public static method L<T>(x: T): string where T: Base\n"
        "    return $\"{x.R.Y}\";\n"
        "  end L;\n"
        "end G;\n";
    expectOutput(runAotModules(modules(lib, "Base()"), "App"), "4");
}

// §23.2: the vtable of an instantiation that the importer makes had no accessors.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040, virtual_property) {
    expectOutput(
        runAotModules(modules(baseClass("  public virtual property P: W => this.V;\n") +
                                  reader("long", "x.P"),
                              kLong),
                      "App"),
        "7000000001");
}

BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           virtual_property_not_overridden_by_a_class_of_the_importer) {
    expectOutput(
        runAotModules(
            modules(baseClass("  public virtual property P: W => this.V;\n"
                              "  public virtual property Q: int => 1;\n") +
                        user("long", "    return $\"{x.P} {x.Q}\";\n"),
                    "E(7000000001L)",
                    "public class E: Base<long>\n"
                    "  public override property Q: int => 9;\n"
                    "  public constructor(v: long) base(v); end constructor;\n"
                    "end E;\n"),
            "App"),
        "7000000001 9");
}

// §28.9: each read gives the reader its own reference to the string.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           virtual_string_property_does_not_leak) {
    const std::string members =
        "  public Z: int;\n"
        "  public virtual property S: string get => $\"z{this.Z}\"; "
        "set => do this.Z := value.Length; end; end;\n";
    const JitResult r = runAotModulesChecked(
        modules(baseClass(members) +
                    user("string",
                         "    for var i in 0..<200 do\n"
                         "      x.S := x.S + \"abc\";\n"
                         "      x.S := \"four\";\n"
                         "    end for;\n"
                         "    return x.S;\n"),
                kString),
        "App");
    if (bezel::test::checkedToolchainSkipped(r)) return;
    expectOutput(r, "z4");
}

// The body calls another class of the module, so the importer cannot rebuild it.
// The exporter's accessor reads only `Z`, which has the same place at any `W`.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           virtual_property_served_by_the_exported_accessor) {
    const std::string lib =
        "public class Util\n"
        "  public static method F(x: int): int => x + 1;\n"
        "end Util;\n"
        "public class Base<W>\n"
        "  public Z: int;\n"
        "  public V: W;\n"
        "  public virtual property U: int => Util.F(this.Z);\n"
        "  public constructor(v: W) this.Z := 4; this.V := v; end constructor;\n"
        "end Base;\n" +
        reader("long", "x.U");
    expectOutput(runAotModules(modules(lib, kLong), "App"), "5");
}

// The exporter's accessor reads `Z` behind a `V` of the size of an `int`.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           exported_accessor_that_reads_moved_storage_is_refused) {
    const std::string lib =
        "public class Util\n"
        "  public static method F(x: int): int => x + 1;\n"
        "end Util;\n" +
        baseClass("  public Z: int;\n"
                  "  public property U: int => Util.F(this.Z);\n",
                  "    this.Z := 4;\n") +
        reader("long", "x.U");
    expectRefusedAtTheCall(runAotModules(modules(lib, kLong), "App"), "U");
}

BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           auto_property_behind_moved_storage_is_refused) {
    const std::string lib =
        baseClass("  public property A: int;\n", "    this.A := 9;\n") +
        kDerivedOfLong + reader("long", "x.A");
    expectRefusedAtTheCall(runAotModules(modules(lib, "D(7000000001L)"), "App"),
                           "A");
}

// The access is an argument of another call in the imported body, which has no
// place in the importer's source.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           refusal_inside_a_nested_call_is_reported_at_the_outer_call) {
    const std::string lib =
        baseClass("  public property A: int;\n", "    this.A := 9;\n") +
        kDerivedOfLong +
        user("long",
             "    Console.WriteLine(Math.Max(x.A, 1));\n    return \"\";\n");
    expectRefusedAtTheCall(runAotModules(modules(lib, "D(7000000001L)"), "App"),
                           "A");
}

// The exporter's accessor formats the element as an `int`. No member of the
// object moves at `long`, so the layout alone does not show it.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           exported_accessor_that_uses_the_type_parameter_is_refused) {
    const std::string lib =
        itemsClass("  public property P: string => Util.S($\"{this.Items[0]}\");\n") +
        reader("long", "x.P");
    const JitResult r = runAotModules(modules(lib, kLong), "App");
    expectRefusedAtTheCall(r, "P");
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// The same accessor read without a bound, in the importer's own source: the
// read itself is refused, at its own place.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           direct_read_of_an_accessor_that_uses_the_type_parameter_is_refused) {
    const std::string lib =
        itemsClass("  public property P: string => Util.S($\"{this.Items[0]}\");\n");
    const JitResult r =
        runAotModules(modules(lib, kLong, "", "$\"{x.P}\""), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:26: this is the property `P` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// The constructor of `Base<long>` is rebuilt in the importer, at the `new` on
// line 5. Its `this.AI := 78` called the exporter's setter, which writes where
// `AI` lies at an `int` argument, and `x.AI` read 0.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           write_through_this_in_a_rebuilt_constructor_is_refused_at_the_new) {
    const std::string lib =
        baseClass("  public property AI: int;\n", "    this.AI := 78;\n");
    const JitResult r = runAotModules(modules(lib, kLong, "", "x.AI"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":5:20: the constructor run here uses the property `AI` of the "
           "imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "at the offset the member has for an `int` argument"));
}

// `h?.P` resolves `P` as `h.P` does (§7.5 rule 2) and called the same accessor:
// it printed the low half of the `long`.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           null_conditional_read_of_an_accessor_that_uses_the_type_parameter_is_refused) {
    const std::string lib =
        itemsClass("  public property P: string => Util.S($\"{this.Items[0]}\");\n");
    const std::string helper =
        "public class H\n"
        "  public static method N(h: Base<long>?): string\n"
        "    return h?.P ?? \"none\";\n"
        "  end N;\n"
        "end H;\n";
    const JitResult r =
        runAotModules(modules(lib, kLong, helper, "H.N(x)"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":5:12: this is the property `P` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// `this.P` in a class of the importer that derives from `Base<long>`: `this`
// carries no arguments, the inheritance clause of `D` does (§14.1).
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           read_through_this_in_a_derived_class_of_the_importer_is_refused) {
    const std::string lib =
        itemsClass("  public property P: string => Util.S($\"{this.Items[0]}\");\n");
    const std::string derived =
        "public class D: Base<long>\n"
        "  public constructor(v: long) base(v); end constructor;\n"
        "  public method R(): string\n"
        "    return this.P;\n"
        "  end R;\n"
        "end D;\n";
    const JitResult r = runAotModules(
        modules(lib, "D(7000000001L)", derived, "x.R()"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:12: this is the property `P` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// The body of `P` does not name `W`; the method that it calls does.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           type_parameter_used_by_a_method_that_the_accessor_calls) {
    const std::string lib =
        itemsClass("  public method First(): string => $\"{this.Items[0]}\";\n"
                   "  public property P: string => Util.S(this.First());\n") +
        reader("string", "x.P");
    const JitResult r = runAotModules(modules(lib, kString), "App");
    expectRefusedAtTheCall(r, "P");
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// `Mid<W>: Base<string>`: the base class has the same argument at every `W`, but
// the exporter compiled `Mid` as if `V` were an `int`. At `Mid<int>` every
// argument is `int` and the accessor still reads the wrong place.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           auto_property_behind_a_base_class_with_a_fixed_argument_is_refused) {
    const std::string lib =
        baseClass("") +
        "public class Mid<W>: Base<string>\n"
        "  public property AI: int;\n"
        "  public constructor(v: string) base(v);\n"
        "    this.AI := 78;\n"
        "  end constructor;\n"
        "end Mid;\n"
        "public class D: Mid<int>\n"
        "  public constructor(v: string) base(v); end constructor;\n"
        "end D;\n"
        "public class G\n"
        "  public static method L<T>(x: T): string where T: Mid<int>\n"
        "    return $\"{x.AI}\";\n"
        "  end L;\n"
        "end G;\n";
    expectRefusedAtTheCall(runAotModules(modules(lib, "D(\"a1\")"), "App"), "AI",
                           "Mid");
}

// The getter of an arrow property is lowered inside the expression that reads
// it, so the code of `P` holds the body of `Q`. Nothing moves here: only the
// declaration of `Q` shows that `P` formats a `W`. It printed the low half.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           sibling_arrow_property_that_uses_the_type_parameter_is_refused) {
    const std::string lib = steadyClass(
        "  public property Q: string => $\"{this.V}\";\n"
        "  public property P: string => Util.S(this.Q);\n");
    const JitResult r = runAotModules(modules(lib, kLong, "", kRead), "App");
    expectReadRefused(r, kUsesTheTypeParameter);
    // §2.8.2: the diagnostic names the instantiation.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is not rebuilt for `Base<long>`"));
}

// The same through the indexer of the object, read in a block getter.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           indexer_of_the_object_that_uses_the_type_parameter_is_refused) {
    const std::string lib = steadyClass(
        "  public property [i: int]: string => $\"{this.V}\";\n"
        "  public property P: string\n"
        "    get => do var s := this[0]; return Util.S(s); end;\n"
        "  end;\n");
    expectReadRefused(runAotModules(modules(lib, kLong, "", kRead), "App"),
                      kUsesTheTypeParameter);
}

// A method that the class calls through its own slot: the slot of an object of
// `Base<long>` held the body compiled for `int`.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           virtual_method_of_the_object_that_uses_the_type_parameter_is_refused) {
    const std::string lib = steadyClass(
        "  public virtual method VM(): string => Util.S($\"{this.V}\");\n"
        "  public property P: string => Util.S(this.VM());\n");
    expectReadRefused(runAotModules(modules(lib, kLong, "", kRead), "App"),
                      kUsesTheTypeParameter);
}

// §31.2.1: the arm is chosen by the type of the exception. The placeholder is
// laid out like `int` but is not the type `int`: the body compiled for it took
// the `Exception` arm at every argument, at `int` too.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           catch_over_the_type_parameter_is_refused_at_int) {
    const std::string lib = steadyClass(
        "  public property P: string\n"
        "    get => do\n"
        "      try\n"
        "        Thr.Go(this.Z - 4);\n"
        "        return Util.S(\"none\");\n"
        "      catch var e: Err<W> => do return Util.S(\"T\"); end,\n"
        "            var e: Exception => do return Util.S(\"other\"); end\n"
        "      end try;\n"
        "    end;\n"
        "  end;\n",
        "",
        "public class Err<Q>: Exception\n"
        "  public constructor(m: string) base(m); end constructor;\n"
        "end Err;\n"
        "public class Thr\n"
        "  public static method Go(k: int)\n"
        "    if k = 0 then throw new Err<int>(\"m\"); end if;\n"
        "  end Go;\n"
        "end Thr;\n");
    expectReadRefused(runAotModules(modules(lib, kInt, "", kRead), "App"),
                      kAsksWhatTheParameterIs);
}

// §19.3: a type test is against the type argument. Through a static method of
// the class, at `Base<int>`, it answered False for an `int`.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           type_test_over_the_type_parameter_is_refused_at_int) {
    const std::string lib = steadyClass(
        "  public O: Object;\n"
        "  private static method SM(o: Object): bool => o is W;\n"
        "  public property P: string => Util.B(SM(this.O));\n",
        "    this.O := v;\n");
    expectReadRefused(runAotModules(modules(lib, kInt, "", kRead), "App"),
                      kAsksWhatTheParameterIs);
}

// §22.3: an `out` argument is written after the call, through the setter. The
// setter compiled for `int` wrote `L` into the storage of `V`.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           out_argument_that_writes_through_an_unfit_setter_is_refused) {
    const std::string lib =
        "public class Util\n"
        "  public static method F(x: int): int => x + 1;\n"
        "end Util;\n" +
        baseClass("  public L: int;\n"
                  "  public property Q: int\n"
                  "    get => do return Util.F(this.L) - 1; end;\n"
                  "    set => do this.L := Util.F(value) - 1; end;\n"
                  "  end;\n",
                  "    this.L := 5;\n");
    const std::vector<bezel::test::ModuleSource> sources = {
        {"Lib", "module Lib;\n" + lib},
        {"App", "module App;\nimport Lib;\n"
                "public class H\n"
                "  public static method Set(out v: int)\n"
                "    v := 78;\n"
                "  end Set;\n"
                "end H;\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    using var x := new Base<long>(7000000001L);\n"
                "    H.Set(out x.Q);\n"
                "    Console.WriteLine($\"{x.L}|{x.V}\");\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n"}};
    const JitResult r = runAotModules(sources, "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":11:15: this is the property `Q` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "at the offset the member has for an `int` argument"));
}

// The self-check of the closed record. `P` is right at every argument and is
// called. With the conditional expression read as a construct that has no
// case, the record says "unknown" and the same body is refused: what the
// recorder cannot read never counts as "does not depend on the argument".
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           construct_without_a_case_is_refused) {
    auto lib = [](const char* tag) {
        return steadyClass(std::string("  public property P: string => "
                                       "Util.S((if this.Z > 3 then \"") +
                           tag + "\" else \"no\"));\n");
    };
    expectOutput(runAotModules(modules(lib("yes"), kLong, "", kRead), "App"),
                 "<yes>");
    ::setenv("BEZEL_DEBUG_ERASED_BODY_WITHOUT_CASE", "conditional", 1);
    const JitResult r =
        runAotModules(modules(lib("closed"), kLong, "", kRead), "App");
    ::unsetenv("BEZEL_DEBUG_ERASED_BODY_WITHOUT_CASE");
    expectReadRefused(r, "an expression of a kind that the compiler does not read");
}

// §23.3: `x.Q += 78` reads and writes through the accessors. For a property
// of a generic class the compound form was not lowered at all and the write
// was dropped, at `int` too. It runs the accessors that fit, and is refused
// like the plain write where they do not.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           compound_assignment_runs_the_accessors_that_fit) {
    const std::string lib =
        "public class Util\n"
        "  public static method F(x: int): int => x + 1;\n"
        "end Util;\n" +
        baseClass("  public L: int;\n"
                  "  public property Q: int\n"
                  "    get => do return Util.F(this.L) - 1; end;\n"
                  "    set => do this.L := Util.F(value) - 1; end;\n"
                  "  end;\n",
                  "    this.L := 5;\n");
    auto app = [](const char* object, const char* statement) {
        return std::vector<bezel::test::ModuleSource>{
            {"Lib", ""},
            {"App", std::string("module App;\nimport Lib;\n"
                                "public class Program\n"
                                "  public static method Main(): int\n"
                                "    using var x := new ") +
                        object + ";\n    " + statement +
                        "\n    Console.WriteLine($\"{x.L}|{x.V}\");\n"
                        "    return 0;\n"
                        "  end Main;\n"
                        "end Program;\n"}};
    };
    auto run = [&](const char* object, const char* statement) {
        auto sources = app(object, statement);
        sources[0].source = "module Lib;\n" + lib;
        return runAotModules(sources, "App");
    };
    expectOutput(run(kInt, "x.Q += 78;"), "83|41");
    expectOutput(run(kInt, "x.Q++;"), "6|41");
    const JitResult r = run(kLong, "x.Q += 78;");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:5: this is the property `Q` of the imported generic class `Base`"));
}

// The direct call of a method that the importer cannot rebuild. The layout of
// `Base<long>` is the placeholder's here, so the older gate let it pass, and
// the body compiled for `int` read half of the element.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           method_that_uses_the_type_parameter_is_refused_at_the_call) {
    const std::string lib = itemsClass(
        "  public method M(): string => Util.S($\"{this.Items[0]}\");\n");
    const JitResult r =
        runAotModules(modules(lib, kLong, "", "x.M()"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:23: this is the method `M` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// §9: a generic record. `P` read `Z` where it lies at an `int` argument.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           property_of_a_generic_record_behind_moved_storage_is_refused) {
    const std::vector<bezel::test::ModuleSource> sources = {
        {"Lib", "module Lib;\n"
                "public class Util\n"
                "  public static method F(x: int): int => x + 1;\n"
                "end Util;\n"
                "public record Base<W>(V: W, Z: int)\n"
                "  public property P: int => Util.F(this.Z);\n"
                "end Base;\n"},
        {"App", "module App;\nimport Lib;\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    var r := new Base<long>(7000000001L, 4);\n"
                "    Console.WriteLine($\"{r.P}|{r.V}\");\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n"}};
    const JitResult r = runAotModules(sources, "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:26: this is the property `P` of the imported generic record `Base`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "at the offset the member has for an `int` argument"));
}

// §11.2: `D` implements `INamed.N` with the property that it inherits from
// `Base<long>`. The slot of its interface table held the accessor compiled
// for `int`, and `i.N` printed the low half.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           interface_slot_filled_by_an_inherited_unfit_accessor_is_refused) {
    const std::string lib = steadyClass(
        "  public property N: string => Util.S($\"{this.V}\");\n");
    const std::string derived =
        "public interface INamed\n"
        "  readonly property N: string;\n"
        "end INamed;\n"
        "public class D: Base<long>, INamed\n"
        "  public constructor(v: long) base(v); end constructor;\n"
        "end D;\n"
        "public class H\n"
        "  public static method Name(i: INamed): string => i.N;\n"
        "end H;\n";
    const JitResult r = runAotModules(
        modules(lib, "D(7000000001L)", derived, "H.Name(x)"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":6:8: this is the property `N` of the imported generic class `Base`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// §2.8.3 rule 4: a `char` is stored as an `int` is, and an accessor that only
// moves the value is right for it (the corpus has that side, s2_8_2_0018).
// One that formats the value is not: it printed 97 for 'a'.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           accessor_that_formats_the_type_parameter_is_refused_at_char) {
    const std::string lib = steadyClass(
        "  public property P: string => Util.S($\"{this.V}\");\n");
    expectReadRefused(
        runAotModules(modules(lib, "Base<char>('a')", "", kRead), "App"),
        kUsesTheTypeParameter);
}

// §2.8.2 clause 2: an object whose vtable would have a slot without a right
// body is refused where it is made. `Get` names `Util`, so it is not rebuilt, and
// it formats a `W`, so the body compiled for `int` prints 97 for 'a'. Left
// null, the slot stopped the program at `x.Get()`. (A body that only returns
// the value after a call is right at `char` and is not refused.)
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           object_with_a_slot_that_has_no_right_body_is_refused_where_it_is_made) {
    const std::string lib = steadyClass(
        "  public virtual method Get(): string => Util.S($\"{this.V}\");\n");
    const JitResult r = runAotModules(
        modules(lib, "Base<char>('a')", "", "x.Get()"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":5:20: the object made here needs the method `Get` of the imported "
           "generic class `Base` in its vtable, and the body of `Get` is not "
           "rebuilt for `Base<char>`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kUsesTheTypeParameter));
}

// The same for the slot of a virtual property, of `GetHashCode` and of a
// virtual indexer: none of them is left null in an object of the class.
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           property_hash_and_indexer_slots_without_a_right_body_are_refused) {
    auto refusedFor = [](const std::string& members, const char* member) {
        const JitResult r = runAotModules(
            modules(steadyClass(members), kLong, "", "x.Z"), "App");
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            r, (std::string(":5:20: the object made here needs ") + member +
                " of the imported generic class `Base` in its vtable")
                   .c_str()));
    };
    refusedFor("  public virtual property P: string => Util.S($\"{this.V}\");\n",
               "the property `P`");
    refusedFor("  public override method GetHashCode(): int =>\n"
               "    Util.S($\"{this.V}\").Length;\n",
               "the method `GetHashCode`");
    refusedFor("  public virtual property [i: int]: string =>\n"
               "    Util.S($\"{this.V}\");\n",
               "the indexer");
}

// A slot is called with the signature of the defining module. A parameter
// that the body leaves alone may differ only if it is passed alike: `W?` is a
// tag and a value for `int` and one pointer for `string`, and `n` arrived in
// another register (the call printed a different number at each run).
BEZEL_TEST(xmod_class_bound_property_spec_14_2_11040,
           slot_parameter_that_is_not_passed_as_for_int_is_refused) {
    const std::string lib = steadyClass(
        "  public virtual method M(y: W?, n: int): int => Util.F(n);\n");
    const JitResult r =
        runAotModules(modules(lib, kString, "", "x.M(null, 7)"), "App");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, ":5:20: the object made here needs the method `M` of the imported "
           "generic class `Base` in its vtable"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is not passed as it is for `int`"));
}
