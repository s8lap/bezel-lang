// Issue #11058 — `Take(e.Value)` over a `DictionaryEntry` was accepted at an
// `owned` parameter, so a value stored in a dictionary got a second owner.
//
// Stdlib §4.8 declares `public record DictionaryEntry<K, V>(Key: K, Value: V);`.
// A record's components are not `owned` (§9.7), and §36.4 *Producers* (v0.376)
// makes the read of a field that is not `owned` a borrow. The classifiers
// looked for the field's symbol, which a standard-library record's component
// does not have. They now ask `sema::readsBuiltinRecordComponent` as well.
//
// On the base every program below is accepted.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

// `body` runs with a dictionary `d` holding the class instance `i`.
std::string program(const std::string& body, const std::string& members = "",
                    const std::string& decls = "") {
    return R"(module M;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class K
  public owned F: I := new I();
  public property G: I => this.F;
  public method Get(): I => this.F;
end K;
)" + decls + R"(public class Program
  static method Take(owned i: I)
    i.Dispose();
  end Take;
)" + members +
           R"(  public static method Main(): int
    using var i := new I();
    using var d := new Dictionary<string, I>();
    d["a"] := i;
)" + body +
           R"(
    return 0;
  end Main;
end Program;
)";
}

constexpr char kBorrowPassed[] =
    "a borrow cannot be passed where an `owned` value is required";

}  // namespace

// The issue's repro and the other sinks.
BEZEL_TEST(dictionary_entry_borrow_11058,
           entry_component_is_refused_at_an_owned_argument_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"dictionary entry",
              program("for var e in d do Take(e.Value); end;")},
             {"sorted dictionary entry",
              program("using var s := new SortedDictionary<string, I>(); "
                      "s[\"a\"] := i; "
                      "for var e in s do Take(e.Value); end;")},
             {"written entry",
              program("Take(new DictionaryEntry<string, I>(\"a\", i).Value);")},
             {"entry parameter",
              program("for var e in d do Program.Use(e); end;",
                      "  static method Use(e: DictionaryEntry<string, I>) "
                      "    Take(e.Value); "
                      "  end Use;\n")},
             {"nullable component",
              program("using var n := new Dictionary<string, I?>(); "
                      "n[\"a\"] := i; "
                      "for var e in n do Take(e.Value!); end;")},
             {"OwningArray.Add",
              program("using var a := new OwningArray<I>(); "
                      "for var e in d do a.Add(e.Value); end;")}},
            kBorrowPassed),
        "");
}

BEZEL_TEST(dictionary_entry_borrow_11058,
           entry_component_is_refused_at_a_store_and_a_return_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned field store",
              program("using var h := new H(); "
                      "for var e in d do h.F := e.Value; end;",
                      "", "public class H public owned F: I := new I(); "
                          "end H;\n")}},
            "borrow of `i` stored into a field would outlive its source"),
        "");
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`return`",
              program("for var e in d do using var x := Program.Get(e); end;",
                      "  static method Get(e: DictionaryEntry<string, I>): "
                      "owned I "
                      "    return e.Value; "
                      "  end Get;\n")}},
            "a borrow cannot be returned as an `owned` value"),
        "");
}

// §38.4: `move` takes a named binding or an `owned` field or slot, and "No
// other operand is admitted". A component is neither; a user's record was
// refused already, but not through `!`, which keeps its operand's
// classification (§36.4).
BEZEL_TEST(dictionary_entry_borrow_11058,
           move_of_an_entry_component_is_refused_spec_38_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"argument", program("for var e in d do Take(move e.Value); end;")},
             {"initializer",
              program("for var e in d do using var x := move e.Value; end;")},
             {"`return`",
              program("for var e in d do using var x := Program.Get(e); end;",
                      "  static method Get(e: DictionaryEntry<string, I>): "
                      "owned I "
                      "    return move e.Value; "
                      "  end Get;\n")},
             {"through `!`",
              program("using var n := new Dictionary<string, I?>(); "
                      "n[\"a\"] := i; "
                      "for var e in n do Take(move e.Value!); end;")},
             {"a user's record through `!`",
              program("var r := new R(\"a\", i); Take(move r.Value!);", "",
                      "public record R(Key: string, Value: I?);\n")}},
            "`move` is not admitted on a non-`owned` field"),
        "");
}

// The positions that ask for a proven borrow (#11263, #11056) see the component
// through `valueOwnership`.
BEZEL_TEST(dictionary_entry_borrow_11058,
           entry_component_is_refused_at_a_yield_and_in_a_literal_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owning iterator",
              program("for var e in d do for var x in Program.Items(e) do "
                      "Console.WriteLine(x.N); end; end;",
                      "  static method Items(e: DictionaryEntry<string, I>): "
                      "IOwningEnumerable<I> "
                      "    yield return e.Value; "
                      "  end Items;\n")}},
            "a borrow cannot be yielded from an owning iterator"),
        "");
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owning literal",
              program("for var e in d do "
                      "using var a: OwningArray<I> := [e.Value]; end;")}},
            "a borrow cannot be stored into a slot of an owning collection "
            "literal"),
        "");
}
