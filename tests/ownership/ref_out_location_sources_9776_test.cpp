// Issue #9776 — a borrow that a callee wrote through a `ref` or `out` argument was
// not counted as a source of the caller's local, so the local could be returned,
// stored in longer-lived storage or read after its source was gone.
//
// §39.1, *A `ref` or plain `out` location outlives the call*: the caller "treats
// each such location as receiving any borrow the call carries: the sources the
// receiver and every plain argument contribute" and what every other `ref`
// argument holds.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& members, const std::string& body) {
    return R"(module M;
public class C public N: int := 5; end C;
public class H public V: C?; public Tok: CancellationToken?; end H;
public record W(V: C?);
public class Program
  static method Set(ref r: C?, x: C) r := x; end Set;
  static method Out(out r: C?, x: C) r := x; end Out;
  static method Both(ref r: C?, ref s: C?) r := s; end Both;
  static method Rec(x: C, out r: W) r := new W(x); end Rec;
  static method None(out r: C?) r := null; end None;
  static method NoToken(out r: CancellationToken?) r := null; end NoToken;
  )" + members + R"(
  public static method Main(): int
    using var ab := new C();
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

// `keep` outlives `bx`; `calls` may hand `c` a borrow of `bx`.
std::string kept(const std::string& calls, const std::string& keep = "C? := null",
                 const std::string& store = "keep := c;") {
    return program("", "var keep: " + keep +
                           "; do var bx := new C(); var c: C? := ab; " + calls +
                           " " + store + " end;");
}

std::string returned(const std::string& head, const std::string& body) {
    return program(head + " " + body + " end Mk;", "");
}

}  // namespace

BEZEL_TEST(ref_out_location_sources_9776,
           location_holds_what_the_call_lends_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"ref, stored", kept("Set(ref c, bx);")},
             {"ref, on one path", kept("if ab.N > 2 then Set(ref c, bx); end;")},
             {"out, stored", kept("Out(out c, bx);")},
             {"another ref", kept("var z: C? := null; z := bx; Both(ref c, ref z);")},
             {"in a collection",
              kept("Set(ref c, bx);", "Array<C> := []", "keep.Add(c!);")},
             {"in a closure", kept("Out(out var d, bx);", "(() -> int)? := null",
                                   "keep := lambda() => d!.N;")},
             {"in a record", kept("Out(out var d, bx);", "W := new W(null)",
                                  "keep := new W(d);")},
             {"record location", kept("Rec(bx, out var d);", "W := new W(null)",
                                      "keep := d;")},
             {"source overwritten",
              program("", "var bx := new C(); Out(out var d, bx); bx := new C(); "
                          "Console.WriteLine(d!.N);")},
             {"record returned",
              returned("static method Mk(): W",
                       "var bx := new C(); Rec(bx, out var w); return w;")},
             {"class returned",
              returned("public method Mk(): C?",
                       "var bx := new C(); Out(out var w, bx); return w;")},
             {"element of the receiver, returned",
              returned("public method Mk(): C?",
                       "var bx := new Dictionary<int, C>(); "
                       "_ := bx.TryGetValue(1, out var w); return w;")}},
            "`bx`"),
        std::string());
}

BEZEL_TEST(ref_out_location_sources_9776,
           location_is_no_source_of_itself_spec_39_1) {
    const auto r = runAotChecked(program("", R"(var h := new H();
    None(out h.V);
    NoToken(out h.Tok);
    Console.WriteLine($"{h.V is null} {h.Tok is null}");)"));
    BEZEL_EXPECT_EQ(r.stdoutText, "True True\n");
}

// A callee that throws leaves the location as it was. A call inside a larger
// expression stores before the next statement reads.
BEZEL_TEST(ref_out_location_sources_9776,
           location_after_a_throw_or_in_a_nested_call_spec_39_1) {
    const std::string members =
        "static method Thr(out r: C?, x: C) if x.N > 0 then "
        "throw new Exception(\"e\"); end; r := x; end Thr;\n"
        "  static method Try(out r: C?, x: C): bool r := x; return true; end Try;\n"
        "  static method FromW(out r: C?, w: W) r := w.V; end FromW;";
    const std::string caught =
        " try Thr(out c, ab); catch e: Exception => Console.WriteLine(1); end; ";
    const std::string after = " bx := new C(); Console.WriteLine(c!.N);";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"the callee throws",
              program(members, "var bx := new C(); var c: C? := bx;" + caught + after)},
             {"the callee throws, then stored",
              program(members, "var k: C? := null; do using var bx := new C(); "
                               "var c: C? := bx;" + caught + "k := c; end;")},
             {"operand of `and`",
              program(members, "var bx := new C(); var b := Try(out var c, bx) and "
                               "true;" + after)},
             {"interpolation hole",
              program(members, "var bx := new C(); var c: C? := null; "
                               "Console.WriteLine($\"{Try(out c, bx)}\");" + after)},
             {"loop condition",
              program(members, "var bx := new C(); var c: C? := null; var i := 0; "
                               "while Try(out c, bx) and i < 1 do i := i + 1; end;" +
                                   after)},
             {"through a record argument",
              program(members, "var bx := new C(); var w := new W(bx); "
                               "FromW(out var c, w);" + after)}},
            "`bx`"),
        std::string());
}
