// Issues #10886, #6737, #6708 and #5879 — a record whose field is of a built-in
// class or `Object`, or is an auto-property, was no borrow-bearing record. It
// outlived what it borrows, and its reads met freed memory.
//
// §9.7: "A field of a class or interface type, built-in ones and `Object`
// included, is borrow-carrying". §9.2: a body record's storage includes its
// auto-properties. §35.3 says the same of a choice's payload.
#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

using Programs = std::vector<std::pair<std::string, std::string>>;

struct Field {
    std::string label;
    std::string type;
    std::string source;
    bool property = false;
};

const std::vector<Field> kFields = {
    {"StringBuilder", "StringBuilder", "new StringBuilder(\"a\")"},
    {"Array", "Array<int>", "new Array<int>()"},
    {"Dictionary", "Dictionary<string, int>", "new Dictionary<string, int>()"},
    {"token source", "CancellationTokenSource", "new CancellationTokenSource()"},
    {"Object", "Object", "new C()"},
    {"auto-property", "C", "new C()", true},
};

// `a` is a local of the field's type, and `W` a record that borrows it.
std::string program(const Field& f, const std::string& members,
                    const std::string& body) {
    const std::string record =
        f.property ? "public record W public property V: " + f.type +
                         "; public constructor(v: " + f.type +
                         ") V := v; end constructor; end W;"
                   : "public record W(V: " + f.type + ");";
    std::string text = R"(module M;
import System.Threading;
public class C public X: int := 5; end C;
)" + record + R"(
public class H public F: W?; end H;
public class Program
  )" + members + R"(
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
    const std::string mark = "$LOCAL";
    for (std::size_t at; (at = text.find(mark)) != std::string::npos;)
        text.replace(at, mark.size(), "var a := " + f.source + ";");
    return text;
}

Programs perField(const std::string& members, const std::string& body) {
    Programs out;
    for (const Field& f : kFields)
        out.emplace_back(f.label, program(f, members, body));
    return out;
}

std::string construct(const std::string& body) {
    return R"(module M;
public class C public X: int := 5; public method Me(): C => this; end C;
public record W(V: C?);
public record O(V: Object?);
public record N(W: W);
public choice Q A(v: Object?), B; end Q;
public class H
  public F: N := new N(new W(null));
end H;
public class Program
  static method Read(q: Q): bool => (case q of A(v) => v is null, B => true);
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(record_builtin_class_field_10886, returned_record_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(perField("static method Mk(): W $LOCAL return new W(a); end Mk;",
                            ""),
                   "returned borrow-bearing record carries a borrow of `a`"),
        std::string());
}

BEZEL_TEST(record_builtin_class_field_10886, outer_local_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(perField("", "var o: W? := null; do $LOCAL var w := new W(a); "
                                "o := w; end; Console.WriteLine(o is null);"),
                   "carries a borrow of `a`, which is disposed first"),
        std::string());
}

BEZEL_TEST(record_builtin_class_field_10886, consumed_source_spec_39_2) {
    Programs programs;
    for (const Field& f : kFields)
        programs.emplace_back(
            f.label,
            program(f, "static method Eat(owned a: " + f.type + ") end Eat;",
                    "$LOCAL var w := new W(a); Eat(move a); "
                    "Console.WriteLine(w.V is null);"));
    BEZEL_EXPECT_EQ(
        notRefused(programs,
                   "cannot consume `a` here: the borrow held by `w` is still live"),
        std::string());
}

BEZEL_TEST(record_builtin_class_field_10886, class_field_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(perField("", "$LOCAL using var h := new H(); h.F := new W(a);"),
                   "may not be stored in an instance field of a class"),
        std::string());
}

BEZEL_TEST(record_builtin_class_field_10886, collection_element_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(perField("", "var xs := new Array<W>(); do $LOCAL "
                                "xs.Add(new W(a)); end; Console.WriteLine(xs.Count);"),
                   "borrow of `a` passed to `.Add(...)` on `xs` would outlive"),
        std::string());
}

// §22.10: a parameter of a primary constructor that a member body reads is
// captured "into a private field".
BEZEL_TEST(record_builtin_class_field_10886,
           captured_primary_constructor_parameter_spec_22_10) {
    BEZEL_EXPECT_EQ(
        notRefused({{"record", R"(module M;
public class C public X: int := 5; end C;
public record W(V: C?);
public class H(w: W)
  public method Go(): int => w.V!.X;
end H;
public class Program
  public static method Main(): int
    var c := new C();
    using var h := new H(new W(c));
    return h.Go();
  end Main;
end Program;
)"}},
                   "primary-constructor parameter `w` is read in a member body"),
        std::string());
}

BEZEL_TEST(record_builtin_class_field_10886, temporary_source_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused({{"at `Object`", construct("var w := new O(new C());")},
                    {"upcast", construct("var w := new O(new C() as Object);")}},
                   "may not be constructed from a temporary bound to its "
                   "borrow-carrying field `V`"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"payload", construct("var q := Q.A(new C());")}},
                   "may not be constructed from a temporary bound to its "
                   "borrow-carrying payload `v` of case `A`"),
        std::string());
}

// The base refused each of these: an arm, `!`, `??` or `as` over a named object
// is no temporary, and a value whose references are all null borrows nothing.
BEZEL_TEST(record_builtin_class_field_10886,
           named_and_null_sources_are_admitted_spec_9_7) {
    const auto r = runAotChecked(construct(R"(var c := new C();
    var d := new C();
    d.X := 6;
    var e: C? := null;
    var first := false;
    var arm := new W((if first then c else d));
    var coalesced := new W(e ?? c);
    e := d;
    var asserted := new W(e!);
    var chained := new W(c.Me().Me());
    using var h := new H();
    Console.WriteLine($"{arm.V!.X} {coalesced.V!.X} {asserted.V!.X} {chained.V!.X}");
    Console.WriteLine($"{h.F.W.V is null} {Read(Q.A(null))} {Read(Q.A(c))}");)"));
    BEZEL_EXPECT_EQ(r.stdoutText, "6 5 6 5\nTrue True False\n");
}
