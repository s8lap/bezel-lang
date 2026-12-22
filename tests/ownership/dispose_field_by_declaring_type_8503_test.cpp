// Issues #8503, #11061 — who may dispose an `owned` field.
//
// §28.6 *Who may call `Dispose()`* (v0.368): the field admission "is by
// declaring type, matching §13.1's class-level privacy: code of class C may
// dispose an `owned` field of any C instance it can reach". §7.5: `?.`
// performs the same access as `.`.
//
// The check compared the spelling instead: it admitted `f` and `this.f` in any
// code, refused `o.f` in the declaring class, and did not look at a `?.` read.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

using Programs = std::vector<std::pair<std::string, std::string>>;

// The labels of the programs that are not refused with exactly one error that
// carries `needle`: empty when every program is.
std::string notRefused(const Programs& programs, const std::string& needle) {
    std::string out;
    for (const auto& [label, source] : programs) {
        const auto r = runAot(source);
        int errors = 0;
        bool matched = false;
        for (const auto& d : r.diagnostics.diagnostics()) {
            if (d.severity != bezel::Severity::Error) continue;
            ++errors;
            matched |= d.message.find(needle) != std::string::npos;
        }
        if (errors != 1 || !matched) out += label + "; ";
    }
    return out;
}

constexpr char kField[] = "cannot call `Dispose()` through a field read";
constexpr char kCollection[] =
    "cannot call `Dispose` on a borrowed owning collection";

// `members` go into class C, `decls` after it; `body` is Main's statement
// list, with two instances `a` and `b` of C in scope.
std::string program(const std::string& members, const std::string& body,
                    const std::string& decls = "") {
    return "module M; "
           "public class I "
           "  public Id: int; "
           "  public constructor(id: int) this.Id := id; end constructor; "
           "  destructor Console.WriteLine($\"drop {this.Id}\"); end destructor; "
           "end I; "
           "public class C "
           "  public owned F: I; "
           "  public owned L: OwningArray<I> := new OwningArray<I>(); "
           "  public static owned readonly S: I := new I(9); "
           "  public constructor(id: int) "
           "    this.F := new I(id); "
           "    this.L.Add(new I(id * 10)); "
           "  end constructor; "
           "  public property P: OwningArray<I> => this.L; " +
           members + "end C; " + decls +
           "public class Program "
           "  public static method Main(): int "
           "    using var a := new C(1); "
           "    using var b := new C(2); " +
           body +
           "    Console.WriteLine(\"end\"); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// What `program` prints when its body disposes `b.F` or `b.L` early: that
// destructor runs before "end", and each object's destructor runs once.
constexpr char kDisposedF[] =
    "drop 2\nend\ndrop 20\ndrop 10\ndrop 1\ndrop 9\n";
constexpr char kDisposedL[] =
    "drop 20\nend\ndrop 2\ndrop 10\ndrop 1\ndrop 9\n";

// The labels of the programs that do not run and print `out`.
std::string notRun(const Programs& programs, const std::string& out) {
    std::string bad;
    for (const auto& [label, source] : programs) {
        const auto r = runAot(source);
        if (r.exitCode != 0 || r.stdoutText != out)
            bad += label + " -> " + r.stdoutText + "; ";
    }
    return bad;
}

}  // namespace

// #8503: the issue's repro, and a field of C that is not `owned`.
BEZEL_TEST(dispose_field_by_declaring_type_8503,
           null_conditional_field_read_is_refused_spec_28_6) {
    BEZEL_EXPECT_EQ(
        notRefused({{"outside C", program("", "var o: C? := b; "
                                              "o?.F?.Dispose(); ")},
                    {"not owned",
                     program("private _r: I? := null; "
                             "public method X(o: C?) o?._r?.Dispose(); end X; ",
                             "a.X(b); ")}},
                   kField),
        "");
}

// §28.4: "an inherited field is a borrow receiver there, its declaring class's
// to dispose". §26.3: an extension block has no declaring class. A static field
// has no owner that is an instance (§22.13).
BEZEL_TEST(dispose_field_by_declaring_type_8503,
           field_read_outside_declaring_type_is_refused_spec_28_6) {
    const std::string derived =
        "public class D: C "
        "  public constructor() base(3); end constructor; "
        "  public method X() ";
    const std::string extension = "extension C public method X() ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"derived this.F", program("", "", derived +
                                        "this.F.Dispose(); end X; end D; ")},
             {"derived F", program("", "", derived +
                                   "F.Dispose(); end X; end D; ")},
             {"extension", program("", "a.X(); ", extension +
                                   "this.F.Dispose(); end X; end extension; ")},
             {"static", program("public static method X() S.Dispose(); end X; ",
                                "C.X(); ")}},
            kField),
        "");
}

// The same rule for an owning collection, whose `?.Dispose()` was not checked.
BEZEL_TEST(dispose_field_by_declaring_type_8503,
           null_conditional_dispose_of_borrowed_owning_collection_is_refused_spec_28_6) {
    BEZEL_EXPECT_EQ(
        notRefused({{"field", program("", "b.L?.Dispose(); ")},
                    {"getter", program("", "b.P?.Dispose(); ")},
                    {"parameter",
                     program("public static method X(l: OwningArray<I>?) "
                             "  l?.Dispose(); "
                             "end X; ",
                             "C.X(b.L); ")}},
                   kCollection),
        "");
}

// #11061: any instance, from any code of the declaring type, §11.6's nested
// types included.
BEZEL_TEST(dispose_field_by_declaring_type_8503,
           field_of_any_instance_is_disposable_in_declaring_type_spec_28_6) {
    BEZEL_EXPECT_EQ(
        notRun({{"instance method",
                 program("public method X(o: C) o.F.Dispose(); end X; ",
                         "a.X(b); ")},
                {"static method",
                 program("public static method X(o: C) o.F.Dispose(); end X; ",
                         "C.X(b); ")},
                {"element",
                 program("public static method X(cs: Array<C>) "
                         "  cs[0].F.Dispose(); "
                         "end X; ",
                         "using var cs := new Array<C>(); "
                         "cs.Add(b); "
                         "C.X(cs); ")},
                {"nested type",
                 program("public class N "
                         "  public static method X(o: C) o.F.Dispose(); end X; "
                         "end N; ",
                         "C.N.X(b); ")}},
               kDisposedF),
        "");
    BEZEL_EXPECT_EQ(
        notRun({{"owning collection",
                 program("public method X(o: C) o.L.Dispose(); end X; ",
                         "a.X(b); ")}},
               kDisposedL),
        "");
}

// The disposal clears the field after it, and must not evaluate the object
// again to find it.
BEZEL_TEST(dispose_field_by_declaring_type_8503,
           object_of_disposed_field_is_evaluated_once_spec_28_6) {
    const std::string me =
        "public method Me(): C Console.WriteLine(\"me\"); return this; end Me; ";
    BEZEL_EXPECT_EQ(
        notRun({{"class", program(me + "public method X(o: C) "
                                       "  o.Me().F.Dispose(); "
                                       "end X; ",
                                  "a.X(b); ")},
                {"class through ?.", program(me + "public method X(o: C) "
                                                  "  o.Me().F?.Dispose(); "
                                                  "end X; ",
                                             "a.X(b); ")}},
               std::string("me\n") + kDisposedF),
        "");
    BEZEL_EXPECT_EQ(
        notRun({{"collection", program(me + "public method X(o: C) "
                                            "  o.Me().L.Dispose(); "
                                            "end X; ",
                                       "a.X(b); ")}},
               std::string("me\n") + kDisposedL),
        "");
}
