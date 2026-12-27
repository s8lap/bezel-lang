// Issue #9404 (ruling #8708) — a local bound from a member read or a call
// (`var v := h.F;`, `var v := h.Get();`) was no holder of `h`, so a use of `v`
// after `h.Dispose()` compiled and read freed memory.
//
// §39.3 lists "a local bound from a member read or call through the variable or
// through such a holder (`var v := a.F;`, `var v := a.Get();`, a borrowing-match
// binding over `a.F`)", "whether or not the field is `owned`". A join carries the
// union of its arms' sources (K7.2), so it is dead once every one of them is.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class D
  public N: int := 7;
  public method Me(): D => this;
end D;
public class H
  public owned Inner: D := new D();
  public owned Opt: D? := new D();
  public owned Items: OwningArray<D> := new OwningArray<D>();
  public Ref: D;
  public constructor(d: D) this.Ref := d; this.Items.Add(new D()); end constructor;
  public property P: D => this.Inner;
  public method Get(): D => this.Inner;
  public method Pick(o: D): D => (if o.N > 100 then o else this.Inner);
  public property [i: int]: D get => this.Inner; end;
end H;
extension H
  public method Ext(): D => this.Inner;
end extension;
public record View(Item: D, Tag: int);
public class Program
  static method Id<T>(x: T): T => x;
  static method Take(owned x: H) x.Dispose(); end Take;
  static method Run(c: bool): int
    using var d := new D();
    var h := new H(d);
    )" + body + R"(
  end Run;
  public static method Main(): int => Program.Run(true);
end Program;
)";
}

// `v` bound from `value`, read after the disposal of `h`.
std::string readAfter(const std::string& value) {
    return program("var v := " + value + "; h.Dispose(); return v.N;");
}

// The labels of the programs that are not refused exactly once for reading a
// disposed value. The error carries a note, so the errors are counted by text.
std::string notRefused(
    const std::vector<std::pair<std::string, std::string>>& programs) {
    const std::string needle = "use of `v` after a dominating explicit Dispose() of";
    std::string out;
    for (const auto& [label, source] : programs) {
        const auto r = runAot(source);
        int count = 0;
        for (const auto& d : r.diagnostics.diagnostics())
            for (auto at = d.message.find(needle); at != std::string::npos;
                 at = d.message.find(needle, at + 1))
                ++count;
        if (count != 1) out += label + "; ";
    }
    return out;
}

}  // namespace

BEZEL_TEST(member_read_holder_9404, member_read_or_call_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned field", readAfter("h.Inner")},
             {"field that is not owned", readAfter("h.Ref")},
             {"property", readAfter("h.P")},
             {"method", readAfter("h.Get()")},
             {"extension method", readAfter("h.Ext()")},
             {"chain", readAfter("h.Get().Me()")},
             {"owning element", readAfter("h.Items[0]")},
             {"`!`", readAfter("h.Opt!")},
             {"cast", readAfter("(h.Inner as D)!")},
             {"through an alias",
              program("var k := h; var v := k.Inner; h.Dispose(); return v.N;")},
             {"alias of the holder",
              program("var w := h.Inner; var v := w; h.Dispose(); return v.N;")},
             {"after a reassignment",
              program("var v := h.Inner; h.Dispose(); h := new H(d); "
                      "var n := v.N; h.Dispose(); return n;")},
             {"`using var`",
              program("using var v := h.Get(); h.Dispose(); return v.N;")},
             {"builder chain",
              program("var b := new StringBuilder(\"a\"); var v := b.Append(\"b\"); "
                      "h.Dispose(); b.Dispose(); return v.Length;")}}),
        std::string());
}

BEZEL_TEST(member_read_holder_9404, join_dies_with_its_last_source_spec_k7_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`if`", readAfter("(if c then h.Inner else h.Ref)")},
             {"`case`", readAfter("(case c of true => h.Get(), _ => h.Inner)")},
             {"`??`", readAfter("h.Opt ?? h.Inner")},
             {"two sources",
              program("var g := new H(d); var v := (if c then h.Inner else "
                      "g.Inner); h.Dispose(); g.Dispose(); return v.N;")}}),
        std::string());
}

BEZEL_TEST(member_read_holder_9404, whole_value_match_binding_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"statement", program("case h.Inner of var v => do h.Dispose(); "
                                   "return v.N; end end case; return 0;")},
             {"over a call", program("case h.Get() of var v => do h.Dispose(); "
                                     "return v.N; end end case; return 0;")}}),
        std::string());
}

// One live source leaves the use to the runtime check, so a join may not be
// refused at the first disposal.
BEZEL_TEST(member_read_holder_9404, join_with_a_live_source_is_kept_spec_39_3) {
    const auto r = runAotChecked(
        program("var v := (if c then d else h.Inner); h.Dispose(); return v.N;"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(r.exitCode, 7);
}

// §19.4: an arm runs after its guard, so the arm's disposal does not dominate what
// the guard reads.
BEZEL_TEST(member_read_holder_9404, guard_runs_before_the_arm_disposes_spec_19_4) {
    std::string wrong;
    for (const std::string& guard : {"v.N = 7", "h.Inner.N = 7"}) {
        const auto r = runAotChecked(
            program("var n := 0; case h.Inner of var v when " + guard +
                    " => do n := v.N; h.Dispose(); end, _ => h.Dispose() end case; "
                    "return n;"));
        if (!r.ran || r.exitCode != 7) wrong += guard + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// §36.5: what a call lends is announced by its signature. An element comes from the
// owning collection it is read from (§36.4).
BEZEL_TEST(member_read_holder_9404, source_is_found_through_a_call_spec_36_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"bare type parameter", readAfter("Id(h.Inner)")},
             {"method with an argument", readAfter("h.Pick(h.Items[0])")},
             {"user indexer", readAfter("h[0]")},
             {"lambda called in place", readAfter("(lambda(): D => h.Inner)()")},
             {"first element", readAfter("h.Items.First()")},
             {"element or null", readAfter("h.Items.FirstOrNull()!")},
             {"element of a query", readAfter("h.Items.Where(lambda(x: D) => true).First()")},
             {"element of a copy", readAfter("h.Items.ToArray()[0]")},
             {"binding atom", readAfter("(var t := h.Inner; t)")}}),
        std::string());
}

// A holder takes its sources from each assignment, not from its declaration only.
BEZEL_TEST(member_read_holder_9404, assigned_holder_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"after `null`",
              program("var v: D? := null; v := h.Inner; h.Dispose(); return v!.N;")},
             {"after another borrow",
              program("var v := d; v := h.Inner; h.Dispose(); return v.N;")},
             {"on both paths", program("var g := new H(d); var v := d; if c then v := h.Inner; "
                                       "else v := g.Inner; end; h.Dispose(); g.Dispose(); "
                                       "return v.N;")}}),
        std::string());
}

// §19.3: a match binding borrows from what the scrutinee did at the match.
BEZEL_TEST(member_read_holder_9404, match_binding_keeps_its_source_spec_19_3) {
    const std::string match = "var x := d; case x of var v => do x := h.Inner; ";
    const std::string end = " end end case; return n;";
    BEZEL_EXPECT_EQ(
        bezel::test::wrongRuns(
            {{"read", program("var n := 0; " + match + "h.Dispose(); n := v.N - 7;" + end), ""},
             {"holder", program("var n := 0; " + match + "var w := v.Me(); h.Dispose(); n := "
                                "w.N - 7;" + end), ""},
             {"moved", program("var n := 0; " + match + "Take(move h); n := v.N - 7;" + end),
              ""},
             {"holder, moved", program("var n := 0; " + match + "var w := v; Take(move h); n := "
                                       "w.N - 7;" + end), ""},
             {"holder through a call, moved",
              program("var n := 0; " + match + "var w := v.Me(); Take(move h); n := w.N - 7;" +
                      end), ""}}),
        std::string());
}

// The other way round: the scrutinee's variable holds something else by the end of `h`.
BEZEL_TEST(member_read_holder_9404, match_binding_dies_with_its_source_spec_39_3) {
    const std::vector<std::pair<std::string, std::string>> matches = {
        {"whole", "var x := h.Inner; case x of var v => do x := d; "},
        {"typed", "var x := h.Opt!; case x of var v: D => do x := d; "},
        {"join", "var x := h.Inner; case (if c then x else h.Get()) of var v => do x := d; "},
        {"record field", "var x := new View(h.Inner, 1); case x of View(var v, _) => do x := new "
                         "View(d, 1); "},
        {"nested", "var x := h.Inner; case x of var u => do x := d; case u of var v => do "}};
    std::vector<std::pair<std::string, std::string>> disposed;
    std::vector<std::pair<std::string, std::string>> consumed;
    for (const auto& [label, match] : matches) {
        const std::string end = (label == "nested" ? " end end case;" : std::string()) +
                                " end end case; return n;";
        for (const std::string use :
             {"n := v.N;", "var f := lambda(): int => v.N; n := f();"}) {
            disposed.push_back({label + " " + use, program("var n := 0; " + match +
                                                           "h.Dispose(); " + use + end)});
            consumed.push_back({label + " " + use, program("var n := 0; " + match +
                                                           "Take(move h); " + use + end)});
        }
        disposed.push_back({label + ", held", program("var n := 0; " + match + "var w := v; "
                                                      "h.Dispose(); n := w.N;" + end)});
        consumed.push_back({label + ", in a record",
                            program("var n := 0; " + match + "var w := new View(v, 1); Take(move "
                                    "h); n := w.Item.N;" + end)});
        consumed.push_back({label + ", overwritten",
                            program("var n := 0; " + match + "h := new H(d); n := v.N;" + end)});
    }
    BEZEL_EXPECT_EQ(
        bezel::test::notRefused(disposed, "after a dominating explicit Dispose() of `h`"),
        std::string());
    BEZEL_EXPECT_EQ(bezel::test::notRefused(consumed, "cannot consume `h` here"),
                    std::string());
}

// Nothing can throw before the first statement of a `try`, and a `Dispose()` that throws has
// disposed the value (§37.2), so the disposal precedes every handler.
BEZEL_TEST(member_read_holder_9404, disposal_that_opens_a_try_dominates_its_handlers_spec_39_3) {
    const std::string local = "var n := 0; var v := h.Inner; ";
    const std::string match = "var n := 0; case h.Inner of var v => do ";
    std::vector<std::pair<std::string, std::string>> programs;
    for (const std::string handler :
         {"finally n := v.N; end try;", "catch var e: Exception => n := v.N; end try;",
          "catch var e: Exception => () finally n := v.N; end try;"}) {
        const std::string statement = "try h.Dispose(); " + handler;
        programs.push_back({"local, " + handler, program(local + statement + " return n;")});
        programs.push_back({"match binding, " + handler,
                            program(match + statement + " end end case; return n;")});
    }
    BEZEL_EXPECT_EQ(
        bezel::test::notRefused(programs, "after a dominating explicit Dispose() of `h`"),
        std::string());
}

// §39.2: consuming the owner while such a holder is read later.
BEZEL_TEST(member_read_holder_9404, owner_is_frozen_while_the_holder_lives_spec_39_2) {
    std::vector<std::pair<std::string, std::string>> programs;
    for (const std::string value :
         {"Id(h.Inner)", "h.Pick(h.Items[0])", "(lambda(): D => h.Inner)()"}) {
        programs.push_back({"moved " + value,
                            program("var v := " + value + "; Take(move h); return v.N;")});
        programs.push_back({"record " + value,
                            program("var v := new View(" + value +
                                    ", 1); Take(move h); return v.Item.N;")});
        programs.push_back({"inline array " + value,
                            program("var v: [1]D := [" + value +
                                    "]; Take(move h); return v[0].N;")});
    }
    BEZEL_EXPECT_EQ(bezel::test::notRefused(programs, "cannot consume `h` here"),
                    std::string());
}
