// Issue #7075 — a store into an `Object` local released the displaced value by the kind of
// the local's first value. A string or a collection that gave way to a box was released
// twice or the box was freed as a string; other displaced values were not freed at all.
//
// §36.3 (v0.390): "`var q: Object := new C(); q := 7;` disposes the `C` at the store and
// leaves `q` outside the ownership rules". A string and a box are runtime-managed (§37.8).
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::AcceptedProgram;
using bezel::test::runAotCheckedLenient;
using bezel::test::wrongRuns;

namespace {

// Runs `body` 50 times, in a method, a constructor, an async method or an iterator that
// is abandoned at its last `yield`. `n` is 0 only in the first run, which prints.
std::string program(const std::string& body, const std::string& kind = "method") {
    std::string decl, call;
    if (kind == "method") {
        decl = "static method Go(n: int) " + body + " end Go;";
        call = "Go(i);";
    } else if (kind == "constructor") {
        decl = "public constructor(n: int) " + body + " end constructor;";
        call = "do using var p := new Program(i); end;";
    } else if (kind == "async") {
        decl = "static async method Go(n: int): Task await Task.Delay(0); " + body +
               " await Task.Delay(0); end Go;";
        call = "await Go(i);";
    } else {
        decl = "static method Go(n: int): IEnumerable<int> yield return 1; " + body +
               " yield return 2; end Go;";
        call = "for var z in Go(i) do if z = 2 then break; end; end;";
    }
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Dq
  public id: int;
  public constructor(i: int) this.id := i; end constructor;
  destructor if this.id = 0 then Console.WriteLine("D0"); end; end destructor;
end Dq;
public class Reader
  public Deserialize: (Array<string>) -> Array<string>;
  public constructor() this.Deserialize := lambda(a: Array<string>) => a; end constructor;
end Reader;
public class Program
  static method Say(n: int, o: Object) if n = 0 then Console.WriteLine(o); end; end Say;
  static method Strings(n: int): owned Array<string>
    var a := new Array<string>(); a.Add("s" + n.ToString()); return a;
  end Strings;
  static method Builder(n: int): owned System.Text.StringBuilder
    var b := new System.Text.StringBuilder(); b.Append(n); return b;
  end Builder;
  static method Take(owned o: Object) end Take;
  )" + decl + R"(
  public static async method Main(): Task<int>
    var i := 0;
    while i < 50 do )" + call + R"( i := i + 1; end;
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(object_slot_displaced_value_7075, a_string_gives_way_spec_37_8) {
    const std::string first = "var o: Object := \"a\" + n.ToString(); ";
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"to a box", program(first + "o := n + 1; Say(n, o);"), "1\n"},
            {"to a string", program(first + "o := \"b\" + n.ToString(); Say(n, o);"), "b0\n"},
            {"to another owner's string",
             program(first + "var s := \"c\" + n.ToString(); o := s; Say(n, o); Say(n, s);"),
             "c0\nc0\n"},
            {"to an instance", program(first + "o := new Dq(n); Say(n, \"x\");"), "x\nD0\n"},
            {"in a loop",
             program(first + "for var i in 0..<3 do if i mod 2 = 0 then o := i; else o := \"k\" + "
                             "i.ToString(); end; end; Say(n, o);"),
             "2\n"},
            {"in a constructor",
             program(first + "o := \"b\" + n.ToString(); Say(n, o);", "constructor"), "b0\n"},
            {"in an async method",
             program(first + "o := \"b\" + n.ToString(); Say(n, o);", "async"), "b0\n"},
            {"in an abandoned iterator",
             program(first + "o := \"b\" + n.ToString(); Say(n, o);", "iterator"), "b0\n"},
        }),
        "");
}

BEZEL_TEST(object_slot_displaced_value_7075, a_collection_gives_way_spec_38_3) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"array to box", program("var o: Object := new Array<int>(); o := n; Say(n, o);"),
             "0\n"},
            {"array to instance",
             program("var o: Object := new Array<int>(); o := new Dq(n); Say(n, \"x\");"),
             "x\nD0\n"},
            {"dictionary to box",
             program("var o: Object := new Dictionary<int, string>(); o := n; Say(n, o);"),
             "0\n"},
            {"instance to dictionary",
             program("var o: Object := new Dq(n); o := new Dictionary<int, string>(); "
                     "Say(n, \"x\");"),
             "D0\nx\n"},
            // §41.1: the array holds a reference to each string.
            {"array of strings to box",
             program("var a := new Array<string>(); a.Add(\"s\" + n.ToString()); "
                     "var o: Object := move a; o := n; Say(n, o);"),
             "0\n"},
            {"a kept array of strings",
             program("var a := new Array<string>(); a.Add(\"s\" + n.ToString()); "
                     "var o: Object := move a; if n > 100 then o := new Dq(1); end; "
                     "Say(n, (o as Array<string>)![0]);"),
             "s0\n"},
            {"a kept array of function values",
             program("var a := new Array<() -> int>(); a.Add(lambda(): int => n); "
                     "var o: Object := move a; if n > 100 then o := new Dq(1); end; "
                     "Say(n, \"x\");"),
             "x\n"},
        }),
        "");
}

// §38.3: "The displaced value is disposed at the store. Of an owning collection, §41.1 says
// that its `Dispose()` reaches every element. Only the run with `n = 0` prints.
BEZEL_TEST(object_slot_displaced_value_7075, an_owning_collection_disposes_its_elements_spec_38_3) {
    const std::string dict =
        "var d := new OwningDictionary<int, Dq>(); d.Add(1, new Dq(n)); d.Add(2, new Dq(n)); ";
    const std::string list =
        "var d := new OwningLinkedList<Dq>(); d.AddLast(new Dq(n)); d.AddLast(new Dq(n)); ";
    const std::string kept = "var o: Object := move d; if n > 100 then o := new Dq(1); end; "
                             "Say(n, \"x\");";
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"a kept dictionary", program(dict + kept), "x\nD0\nD0\n"},
            {"a kept dictionary in an async method", program(dict + kept, "async"),
             "x\nD0\nD0\n"},
            {"a kept list", program(list + kept), "x\nD0\nD0\n"},
            {"dictionary to string",
             program(dict + "var o: Object := move d; o := \"s\"; Say(n, o);"),
             "D0\nD0\ns\n"},
            {"list to list",
             program(list + "var o: Object := move d; var e := new OwningLinkedList<Dq>(); "
                            "e.AddLast(new Dq(n)); o := move e; Say(n, \"x\");"),
             "D0\nD0\nx\nD0\n"},
            {"box to dictionary", program(dict + "var o: Object := n; o := move d; Say(n, \"x\");"),
             "x\nD0\nD0\n"},
            {"instance to dictionary",
             program(dict + "var o: Object := new Dq(n); o := move d; Say(n, \"x\");"),
             "D0\nx\nD0\nD0\n"},
        }),
        "");
}

BEZEL_TEST(object_slot_displaced_value_7075, a_string_builder_gives_way_spec_38_3) {
    const std::string first = "var o: Object := new System.Text.StringBuilder(); ";
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"to a box", program(first + "o := n; Say(n, o);"), "0\n"},
            {"to a string", program(first + "o := \"a\" + n.ToString(); Say(n, o);"), "a0\n"},
            {"to an instance", program(first + "o := new Dq(n); Say(n, \"x\");"), "x\nD0\n"},
        }),
        "");
}

BEZEL_TEST(object_slot_displaced_value_7075, a_box_is_released_once_spec_8_6) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"instance, then a box",
             program("var o: Object := new Object(); o := n; Say(n, o);"), "0\n"},
            {"a parameter's box, then an instance",
             program("var o: Object := n; o := new Dq(n); Say(n, \"x\");"), "x\nD0\n"},
        }),
        "");
}

// §41.1: an array of strings holds a reference to each of them and gives it back when it is
// disposed, also where the array is known as an `Object` only.
BEZEL_TEST(object_slot_displaced_value_7075, an_array_gives_its_strings_back_spec_41_1) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"stored after an instance",
             program("var o: Object := new Dq(n); o := Strings(n); "
                     "Say(n, (o as Array<string>)![0]);"),
             "D0\ns0\n"},
            {"stored after an array", program("var o: Object := Strings(n); o := Strings(n + 1); "
                                              "Say(n, (o as Array<string>)![0]);"),
             "s1\n"},
            {"stored twice after an instance",
             program("var o: Object := new Dq(n); o := Strings(n); o := Strings(n + 1); "
                     "Say(n, \"x\");"),
             "D0\nx\n"},
            {"handed to an owned parameter",
             program("var o: Object := Strings(n); Take(move o); Say(n, \"x\");"), "x\n"},
            // Boundary control: a fix that drops the builder's own release, because a store
            // may have replaced it, loses the strings of the array (72 bytes per run).
            {"stored after a new builder",
             program("var o: Object := new System.Text.StringBuilder(); o := Strings(n); "
                     "Say(n, (o as Array<string>)![0]);"),
             "s0\n"},
        }),
        "");
}

// §38.3: the first value may come from a call. The scope end freed whatever the slot held
// then as a collection: in an async method, in an iterator, in a lambda, and in a method
// that has moved the first value away.
BEZEL_TEST(object_slot_displaced_value_7075, a_collection_from_a_call_gives_way_spec_38_3) {
    const std::string text = "o := \"t\" + n.ToString(); Say(n, o);";
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"array to string in an async method",
             program("var o: Object := Strings(n); " + text, "async"), "t0\n"},
            {"builder to string in an async method",
             program("var o: Object := Builder(n); " + text, "async"), "t0\n"},
            {"array to string in a lambda",
             program("var f := lambda() => do var o: Object := Strings(n); " + text +
                     " end; f();"),
             "t0\n"},
            // Boundary control: the ownership pass keeps no state for a store in a lambda
            // body, so a fix that leaves every displaced collection of an `Object` local to
            // that state loses this array (about 320 bytes per run).
            {"array to array in a lambda",
             program("var f := lambda() => do var o: Object := Strings(n); "
                     "o := Strings(n + 1); Say(n, (o as Array<string>)![0]); end; f();"),
             "s1\n"},
            {"array to instance after a move",
             program("var o: Object := Strings(n); Take(move o); o := new Dq(n); "
                     "Say(n, \"x\");"),
             "x\nD0\n"},
        }),
        "");
    // A box or a string that takes the place of a moved collection is not released yet
    // (it leaks), and neither is a string that takes the place of a collection in an
    // iterator; it is no longer freed as a collection.
    {
        const auto r =
            runAotCheckedLenient(program("var o: Object := Strings(n); " + text, "iterator"));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, "t0\n");
    }
    for (const char* first : {"Strings(n)", "Builder(n)"})
        for (const char* next : {"n + 1", "\"t\" + n.ToString()"}) {
            const auto r = runAotCheckedLenient(
                program(std::string("var o: Object := ") + first + "; Take(move o); o := " +
                        next + "; Say(n, \"x\");"));
            BEZEL_EXPECT_TRUE(r.ran);
            BEZEL_EXPECT_EQ(r.exitCode, 0);
            BEZEL_EXPECT_EQ(r.stdoutText, "x\n");
        }
}

// §36.3, §38.3: a collection that a standard-library call returns `owned` (stdlib §4.4
// `ToArray(): owned Array<T>`, §9.6 `Split`) is the local's own, so a store disposes it. A
// loan that took its place is its owner's.
BEZEL_TEST(object_slot_displaced_value_7075, a_library_collection_gives_way_spec_38_3) {
    const std::string source = "using var xs := Strings(n); ";
    const std::string first = source + "var o: Object := xs.ToArray(); ";
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"to a box", program(first + "o := n; Say(n, o);"), "0\n"},
            {"to a string", program(first + "o := \"t\" + n.ToString(); Say(n, o);"), "t0\n"},
            {"to an instance", program(first + "o := new Dq(n); Say(n, \"x\");"), "x\nD0\n"},
            {"split to a box",
             program("var o: Object := \"a,b\".Split(\",\"); o := n; Say(n, o);"), "0\n"},
            {"to a loan, then a box", program(first + "o := xs; o := n + 1; Say(n, o);"),
             "1\n"},
            {"stored by an assignment",
             program(source + "var o: Object := new Dq(n); o := xs.ToArray(); "
                              "o := \"t\" + n.ToString(); Say(n, o);"),
             "D0\nt0\n"},
            {"stored twice, through `!` and an `if` expression",
             program(source + "var o: Object := (if n mod 2 = 0 then xs.ToArray() else "
                              "xs.Reversed()); o := xs.ToArray()!; o := n; Say(n, o);"),
             "0\n"},
            {"a `case` expression of two calls",
             program(source + "var o: Object := (case n mod 2 of 0 => xs.ToArray(), "
                              "_ => xs.Reversed()); o := n; Say(n, o);"),
             "0\n"},
            {"a function value named like a library call lends",
             program(source + "var f := new Reader(); var o: Object := f.Deserialize(xs); "
                              "o := n; Say(n, o); Say(n, xs[0]);"),
             "0\ns0\n"},
        }),
        "");
    // A path that stored the array of a function value: the local may hold a loan, so the
    // store frees nothing (the library's array leaks on the other path). It freed the
    // loan before.
    const auto r = runAotCheckedLenient(
        program(source + "var g := lambda(a: Array<string>) => a; "
                         "var o: Object := xs.ToArray(); if n mod 2 = 0 then o := g(xs); end; "
                         "o := n + 3; Say(n, o); Say(n, xs[0]);"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\ns0\n");
}
