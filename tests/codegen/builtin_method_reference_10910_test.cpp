// Codegen — a bound method reference (§27.6) to a method the stdlib declares on
// a built-in type (#10910).
//
// "Method references work for static methods, instance methods (the instance is
// captured at formation — by reference for class- or interface-typed receivers,
// by copy for value-shaped receivers ...)". A built-in type's method has no
// declaration in the program, so the reference had no type and lowered to
// nothing: the call through it read a null function value, or the store of it
// was dropped.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

std::string source(const std::string& decls, const std::string& body) {
    return "module M;\nimport System;\nimport System.Threading;\n"
           "import System.Diagnostics;\n" +
           decls + "  public static method Main(): int\n" + body +
           "    return 0;\n  end Main;\nend C;\n";
}

std::string run(const std::string& body, const std::string& decls = "class C\n") {
    auto r = runAot(source(decls, body));
    return r.ran && r.exitCode == 0 ? r.stdoutText : "<did-not-run>";
}

std::string firstError(const std::string& body,
                       const std::string& decls = "class C\n") {
    auto r = runAot(source(decls, body));
    if (r.ran) return "<ran>";
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) return d.message;
    return "<no error>";
}

}  // namespace

BEZEL_TEST(codegen_builtin_method_reference_10910,
           issue_repro_exception_tostring_spec_27_6) {
    BEZEL_EXPECT_EQ(run("    using var e := new InvalidOperationException(\"m\");\n"
                        "    var f: () -> string := e.ToString;\n"
                        "    Console.WriteLine(f() = e.ToString());\n"
                        "    f := lambda() => \"old\";\n"
                        "    f := e.ToString;\n"
                        "    Console.WriteLine(f() = \"old\");\n"),
                    "True\nFalse\n");
}

// The overloads of one name, each selected by the target's signature.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           overload_selected_by_target_spec_27_6) {
    BEZEL_EXPECT_EQ(run("    var sb := new StringBuilder();\n"
                        "    var s: (string) -> StringBuilder := sb.Append;\n"
                        "    var n: (int) -> StringBuilder := sb.Append;\n"
                        "    var c: (char) -> StringBuilder := sb.Append;\n"
                        "    var l: (long) -> StringBuilder := sb.Append;\n"
                        "    _ := s(\"a\"); _ := n(5); _ := c('z');\n"
                        "    _ := l(5000000000L);\n"
                        "    var t := sb.ToString;\n"
                        "    Console.WriteLine(t());\n"),
                    "a5z5000000000\n");
}

// "by copy for value-shaped receivers": the reference keeps the value it was
// formed on.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           value_receiver_is_copied_spec_27_6) {
    BEZEL_EXPECT_EQ(run("    var d := DateTime.FromTicks(0L);\n"
                        "    var f: (double) -> DateTime := d.AddDays;\n"
                        "    d := d.AddDays(20.0);\n"
                        "    Console.WriteLine(f(1.0).Day);\n"
                        "    var r := 1..5;\n"
                        "    var c: (int) -> bool := r.Contains;\n"
                        "    Console.WriteLine(c(3)); Console.WriteLine(c(9));\n"),
                    "2\nTrue\nFalse\n");
}

// A `string`, a number and a user type that does not override the member.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           primitive_and_user_receivers_spec_27_6) {
    BEZEL_EXPECT_EQ(run("    var s := \"hello\";\n"
                        "    var u: () -> string := s.ToUpper;\n"
                        "    var b: (int, int) -> string := s.Substring;\n"
                        "    var n := 42;\n"
                        "    var g: () -> string := n.ToString;\n"
                        "    var h: (int) -> string := n.ToString;\n"
                        "    var p := new P(4);\n"
                        "    var t: () -> string := p.ToString;\n"
                        "    Console.WriteLine(u()); Console.WriteLine(b(1, 3));\n"
                        "    Console.WriteLine(g()); Console.WriteLine(h(16));\n"
                        "    Console.WriteLine(t() = p.ToString());\n",
                        "record P(A: int);\nclass C\n"),
                    "HELLO\nell\n42\n2a\nTrue\n");
}

// An argument, an element added to a collection, and a `scoped` parameter
// (§40.1 admits a reference whose receiver is declared before the bounding
// object).
BEZEL_TEST(codegen_builtin_method_reference_10910,
           reference_as_argument_element_and_scoped_spec_28_14) {
    BEZEL_EXPECT_EQ(
        run("    using var a := new CancellationTokenSource();\n"
            "    using var b := new CancellationTokenSource();\n"
            "    using var link := a.Token.Register(b.Cancel);\n"
            "    C.Run(a.Cancel);\n"
            "    Console.WriteLine(b.IsCancellationRequested);\n"
            "    using var w := new Stopwatch();\n"
            "    using var fs := new Array<() -> ()>();\n"
            "    fs.Add(w.Start); fs.Add(w.Stop); fs.Add(w.Start);\n"
            "    for var g in fs do g(); end for;\n"
            "    Console.WriteLine(w.IsRunning);\n",
            "class C\n"
            "  static method Run(f: () -> ()) f(); end Run;\n"),
        "True\nTrue\n");
    // "every captured local source is declared before `L`" (§40.1): the
    // receiver is the capture, a built-in class as a user class.
    BEZEL_EXPECT_TRUE(
        firstError("    using var a := new CancellationTokenSource();\n"
                   "    if true then\n"
                   "      using var b := new CancellationTokenSource();\n"
                   "      _ := a.Token.Register(b.Cancel);\n"
                   "    end if;\n"
                   "    a.Cancel();\n")
            .find("a capture-bearing closure is not admitted here") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("    using var e := new EventSource<int>();\n"
                   "    if true then\n"
                   "      using var u := new EventSource<int>();\n"
                   "      e.Add(u.Raise);\n"
                   "    end if;\n"
                   "    e.Raise(3);\n")
            .find("captured source `u` is not declared before the bounding "
                  "`using var` `e`") != std::string::npos);
}

// The receiver's type argument is the enclosing method's: each instantiation
// calls at its own width.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           generic_body_at_two_widths_spec_14_1) {
    BEZEL_EXPECT_EQ(
        run("    using var a := new Atomic<int>(1);\n"
            "    Console.WriteLine(C.Swap<int>(a, 5));\n"
            "    using var b := new Atomic<long>(2L);\n"
            "    Console.WriteLine(C.Swap<long>(b, 500000000000L));\n"
            "    Console.WriteLine(a.Value); Console.WriteLine(b.Value);\n",
            "class C\n"
            "  static method Swap<T>(a: Atomic<T>, v: T): T where T: value\n"
            "    var f: (T) -> T := a.Exchange;\n"
            "    return f(v);\n"
            "  end Swap;\n"),
        "1\n2\n5\n500000000000\n");
}

// An `owned` result, a `scoped` parameter and an `owned` parameter keep their
// slots in the formed type ("modifier slots must match exactly").
BEZEL_TEST(codegen_builtin_method_reference_10910,
           ownership_slots_spec_27_6) {
    BEZEL_EXPECT_EQ(
        run("    using var m := new Mutex();\n"
            "    for var i in 1..50 do\n"
            "      var f: () -> owned Lock := m.Acquire;\n"
            "      using var l := f();\n"
            "    end for;\n"
            "    using var s := new EventSource<int>();\n"
            "    var sub := s.Subscribe;\n"
            "    using var u := sub(lambda(x) => Console.WriteLine(x));\n"
            "    var raise: (int) -> () := s.Raise;\n"
            "    raise(7);\n"
            "    using var t := new TaskCompletionSource<int>();\n"
            "    var fail: (owned Exception) -> bool := t.TrySetException;\n"
            "    Console.WriteLine(fail(new InvalidOperationException(\"q\")));\n"),
        "7\nTrue\n");
}

// §27.7.1: two references to one method are equal when their receivers are the
// same object.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           equality_reads_the_receiver_spec_27_7_1) {
    BEZEL_EXPECT_EQ(run("    using var a := new CancellationTokenSource();\n"
                        "    using var b := new CancellationTokenSource();\n"
                        "    var f: () -> () := a.Cancel;\n"
                        "    var g: () -> () := a.Cancel;\n"
                        "    var h: () -> () := b.Cancel;\n"
                        "    Console.WriteLine(f = g);\n"
                        "    Console.WriteLine(f = h);\n"),
                    "True\nFalse\n");
}

// `x?.M` forms the reference or gives null (§7.5), and it binds the receiver
// `x.M` binds: the reference borrows `x` and may not outlive it (§39.1), nor
// be live where `x` is consumed (§39.2).
BEZEL_TEST(codegen_builtin_method_reference_10910,
           null_conditional_spelling_spec_7_5) {
    const std::string decls =
        "class H public F: (() -> ())? := null; end H;\n"
        "class C\n"
        "  static method IsNull(n: CancellationTokenSource?): bool\n"
        "    var g: (() -> ())? := n?.Cancel; return g = null;\n"
        "  end IsNull;\n"
        "  static method Eat(owned c: CancellationTokenSource) _ := c; end Eat;\n";
    BEZEL_EXPECT_EQ(run("    using var s := new CancellationTokenSource();\n"
                        "    var f: (() -> ())? := s?.Cancel;\n"
                        "    if f <> null then f(); end if;\n"
                        "    Console.WriteLine(s.IsCancellationRequested);\n"
                        "    Console.WriteLine(C.IsNull(null));\n"
                        "    Console.WriteLine(C.IsNull(s));\n",
                        decls),
                    "True\nTrue\nFalse\n");
    const std::string inner =
        "    if true then\n"
        "      using var c: CancellationTokenSource? := "
        "new CancellationTokenSource();\n";
    BEZEL_EXPECT_TRUE(
        firstError("    var f: (() -> ())? := null;\n" + inner +
                   "      f := c?.Cancel;\n    end if;\n", decls)
            .find("borrow held by `f` would outlive its source `c`") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("    var f: () -> () := lambda() => do end;\n" + inner +
                   "      f := c?.Cancel ?? f;\n    end if;\n", decls)
            .find("borrow held by `f` would outlive its source `c`") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("    using var h := new H();\n" + inner +
                   "      h.F := c?.Cancel;\n    end if;\n", decls)
            .find("borrow of `c` stored into a field would outlive its "
                  "source") != std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("    var c := new CancellationTokenSource();\n"
                   "    var f := c?.Cancel;\n"
                   "    C.Eat(move c);\n"
                   "    if f <> null then f(); end if;\n", decls)
            .find("cannot consume `c` here: the borrow held by `f` is "
                  "still live") != std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("",
                   "class C\n"
                   "  static method Mk(out f: (() -> ())?)\n"
                   "    using var c := new CancellationTokenSource();\n"
                   "    f := c?.Cancel;\n"
                   "  end Mk;\n")
            .find("borrow of `c` written through an out/ref parameter "
                  "would outlive its source") != std::string::npos);
}

BEZEL_TEST(codegen_builtin_method_reference_10910,
           overloaded_without_target_is_ambiguous_spec_27_6) {
    const std::string e =
        firstError("    var sb := new StringBuilder();\n"
                   "    var f := sb.Append;\n");
    BEZEL_EXPECT_TRUE(e.find("is overloaded and has no target type") !=
                      std::string::npos);
}

// The reference borrows its receiver: a use after the receiver's disposal is
// refused as for a user class (§28.2).
BEZEL_TEST(codegen_builtin_method_reference_10910,
           use_after_receiver_disposal_refused_spec_28_2) {
    const std::string e =
        firstError("    var c := new CancellationTokenSource();\n"
                   "    var f: () -> () := c.Cancel;\n"
                   "    c.Dispose();\n"
                   "    f();\n");
    BEZEL_EXPECT_TRUE(e.find("use of `f` after a dominating explicit "
                             "Dispose()") != std::string::npos);
}

BEZEL_TEST(codegen_builtin_method_reference_10910,
           dispose_reference_refused_spec_27_6) {
    const std::string e =
        firstError("    using var c := new CancellationTokenSource();\n"
                   "    var f: () -> () := c.Dispose;\n");
    BEZEL_EXPECT_TRUE(e.find("a method reference to `Dispose` is a compile "
                             "error") != std::string::npos);
    const std::string i =
        firstError("    using var c := new CancellationTokenSource();\n"
                   "    var d: IDisposable := c;\n"
                   "    var f: () -> () := d.Dispose;\n");
    BEZEL_EXPECT_TRUE(i.find("a method reference to `Dispose` is a compile "
                             "error") != std::string::npos);
}

// "by copy for value-shaped receivers — a record, ..., a copyable choice, ...
// `string` and a function value": the reference owns its copy, so it may
// outlive the binding it was formed on.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           captured_copy_is_owned_spec_27_6) {
    BEZEL_EXPECT_EQ(
        run("    for var i in 1..200 do\n"
            "      var c := C.OfChoice(i); var r := C.OfRecord(i);\n"
            "      var s := C.OfString(i); var f := C.OfFunction(i);\n"
            "      if c() <> \"Ch.One(s: a\" + i.ToString() + \")\" then\n"
            "        Console.WriteLine(\"choice\"); end if;\n"
            "      if r() <> \"R(s: a\" + i.ToString() + \")\" then\n"
            "        Console.WriteLine(\"record\"); end if;\n"
            "      if s() <> \"A\" + i.ToString() then\n"
            "        Console.WriteLine(\"string\"); end if;\n"
            "      if f() <> \"() -> string\" then\n"
            "        Console.WriteLine(\"function\"); end if;\n"
            "    end for;\n"
            "    Console.WriteLine(\"end\");\n",
            "choice Ch One(s: string), Two; end Ch;\n"
            "record R(s: string);\n"
            "class C\n"
            "  static method OfChoice(i: int): () -> string\n"
            "    var v := Ch.One(\"a\" + i.ToString()); return v.ToString;\n"
            "  end OfChoice;\n"
            "  static method OfRecord(i: int): () -> string\n"
            "    var v := new R(\"a\" + i.ToString()); return v.ToString;\n"
            "  end OfRecord;\n"
            "  static method OfString(i: int): () -> string\n"
            "    var v := \"a\" + i.ToString(); return v.ToUpper;\n"
            "  end OfString;\n"
            "  static method OfFunction(i: int): () -> string\n"
            "    var k := \"a\" + i.ToString();\n"
            "    var v: () -> string := lambda() => k; return v.ToString;\n"
            "  end OfFunction;\n"),
        "end\n");
}

// "The instance is captured at formation": the receiver runs there, once.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           receiver_is_evaluated_once_spec_27_6) {
    BEZEL_EXPECT_EQ(
        run("    using var q := new Q();\n"
            "    var a: () -> () := q.S().Cancel;\n"
            "    var b: () -> () := q.W().Start;\n"
            "    var d: (double) -> DateTime := q.D().AddDays;\n"
            "    var r: (int) -> bool := q.R().Contains;\n"
            "    a(); b(); Console.WriteLine(d(1.0).Day); Console.WriteLine(r(2));\n"
            "    Console.WriteLine(q.N);\n",
            "class Q\n"
            "  private owned readonly c: CancellationTokenSource := new CancellationTokenSource();\n"
            "  private owned readonly w: Stopwatch := new Stopwatch();\n"
            "  public N: int := 0;\n"
            "  public method S(): CancellationTokenSource N := N + 1; return c; end S;\n"
            "  public method W(): Stopwatch N := N + 10; return w; end W;\n"
            "  public method D(): DateTime N := N + 100; return DateTime.FromTicks(0L); end D;\n"
            "  public method R(): Range<int> N := N + 1000; return 1..5; end R;\n"
            "end Q;\n"
            "class C\n"),
        "2\nTrue\n1111\n");
}

// The argument of a LINQ operator is typed a second time at the element type,
// and that type selects the overload: `CompareTo(string)` of a `string` and
// `ToString(radix)` of an `int` here.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           reference_as_linq_argument_spec_27_6) {
    BEZEL_EXPECT_EQ(
        run("    var xs: Array<int> := [1, 3]; var n := 2;\n"
            "    for var i in xs.Select(n.CompareTo) do\n"
            "      Console.WriteLine(i); end for;\n"
            "    var ss: Array<string> := [\"b\", \"z\"]; var t := \"xaby\";\n"
            "    for var c in ss.Select(t.CompareTo) do\n"
            "      Console.WriteLine(c); end for;\n"
            "    var bases: Array<int> := [2, 16]; var ten := 10;\n"
            "    for var d in bases.Select(ten.ToString) do\n"
            "      Console.WriteLine(d); end for;\n"
            "    for var s in ss.Where(t.Contains) do\n"
            "      Console.WriteLine(s); end for;\n"
            "    for var i in 1..200 do\n"
            "      if xs.Select(n.CompareTo).Count() <> 2 then\n"
            "        Console.WriteLine(\"count\"); end if;\n"
            "    end for;\n"),
        "1\n-1\n1\n-1\n1010\na\nb\n");
}

// A reference over a value-shaped receiver "has no receiver identity: two
// separate evaluations compare unequal"; over a class receiver they are equal.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           copied_receiver_has_no_identity_spec_27_7_1) {
    BEZEL_EXPECT_EQ(run("    var s := \"abc\"; var r := 1..3; var n := 4;\n"
                        "    Console.WriteLine(s.ToUpper = s.ToUpper);\n"
                        "    Console.WriteLine(r.Contains = r.Contains);\n"
                        "    Console.WriteLine(n.CompareTo = n.CompareTo);\n"
                        "    using var b := new StringBuilder();\n"
                        "    Console.WriteLine(b.ToString = b.ToString);\n"),
                    "False\nFalse\nFalse\nTrue\n");
}

// The local is a nullable function value, not the `string` that a call of the
// member gives.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           null_conditional_reference_without_target_spec_7_5) {
    BEZEL_EXPECT_EQ(
        run("    using var e := new InvalidOperationException(\"m\");\n"
            "    using var w := new Stopwatch();\n"
            "    var x: InvalidOperationException? := e;\n"
            "    for var i in 1..200 do\n"
            "      var f := x?.ToString; var g := w?.ToString;\n"
            "      if f = null or g = null then\n"
            "        Console.WriteLine(\"null\"); end if;\n"
            "      if i = 1 then Console.WriteLine($\"{f}\"); end if;\n"
            "      if f <> null then\n"
            "        if f() <> e.ToString() then\n"
            "          Console.WriteLine(\"text\"); end if;\n"
            "      end if;\n"
            "    end for;\n"),
        "() -> string\n");
}

// A reference borrows a class receiver, a built-in class as a user class: it
// may not leave the scope of an `owned` parameter or of a `?.` receiver
// (§36.1, §39.1), nor the arm that caught its receiver (§31.1: "Exception
// instances themselves cannot escape the arm that caught them").
BEZEL_TEST(codegen_builtin_method_reference_10910,
           escaping_reference_refused_spec_39_1) {
    const auto refused = [](const std::string& method) {
        return firstError("", "class C\n" + method);
    };
    const std::string owned = "returned closure captures `c` whose source is "
                              "disposed at scope end";
    BEZEL_EXPECT_TRUE(
        refused("  static method Mk(owned c: StringBuilder): () -> string\n"
                "    return c.ToString;\n  end Mk;\n")
            .find(owned) != std::string::npos);
    BEZEL_EXPECT_TRUE(
        refused("  static method Mk(owned c: Atomic<int>): (int) -> int\n"
                "    return c.Exchange;\n  end Mk;\n")
            .find(owned) != std::string::npos);
    BEZEL_EXPECT_TRUE(
        refused("  static method Mk(owned c: CancellationTokenSource?): (() -> ())?\n"
                "    return c?.Cancel;\n  end Mk;\n")
            .find(owned) != std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("    var f: () -> string := lambda() => \"\";\n"
                   "    try\n"
                   "      throw new InvalidOperationException(\"m\");\n"
                   "    catch e: InvalidOperationException =>\n"
                   "      f := e.ToString;\n"
                   "    end;\n"
                   "    Console.WriteLine(f());\n")
            .find("caught exception `e` may not be assigned to `f`") !=
        std::string::npos);
}

// A reference whose receiver is read through a local that views the object is
// formed, and borrows what the local borrows (§27.6, §39.1 clause 2).
BEZEL_TEST(codegen_builtin_method_reference_10910,
           reference_through_a_view_borrows_its_source_spec_27_6) {
    const std::string own =
        "    using var c := new CancellationTokenSource();\n"
        "    using var xs := new OwningArray<CancellationTokenSource>();\n"
        "    xs.Add(new CancellationTokenSource());\n";
    const std::string show =
        "    Console.WriteLine($\"{c.IsCancellationRequested} \"\n"
        "        + $\"{xs[0].IsCancellationRequested}\");\n";
    const char* decls = "class C\n  static method Run(f: () -> ()) f(); end Run;\n";
    for (const char* body :
         {"var d := c; var f: () -> () := d.Cancel; f();\n",
          "var d: CancellationTokenSource? := c; var f := d?.Cancel;\n"
          "    if f <> null then f(); end if;\n",
          "var d := c; var e := d; C.Run(e.Cancel);\n",
          "var o: Object := c;\n"
          "    var f: () -> () := (o as CancellationTokenSource)!.Cancel; f();\n"})
        BEZEL_EXPECT_EQ(run(own + "    " + body + show, decls), "True False\n");
    BEZEL_EXPECT_EQ(run(own + "    var d := xs[0]; var f: () -> () := d.Cancel; f();\n" +
                            show,
                        decls),
                    "False True\n");
    for (const char* view : {"var d := z; return d.Cancel;",
                             "var d: Object := z;\n"
                             "    return (d as CancellationTokenSource)!.Cancel;"})
        BEZEL_EXPECT_TRUE(
            firstError("", std::string("class C\n  static method Mk(): () -> ()\n"
                                       "    var z := new CancellationTokenSource();\n"
                                       "    ") +
                               view + "\n  end Mk;\n")
                .find("returned closure captures `d`, a borrow of `z`") !=
            std::string::npos);
}

// narrow #10910: a reference is refused where it is formed when its receiver is
// read through a captured view, when the receiver is no binding, and when the
// reference is the value of a conditional arm. Each of these was accepted and
// lowered to nothing. A loop variable is a borrow of its element (§39.1, #11398),
// so a reference through one is formed.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           reference_through_a_loop_or_captured_view_spec_27_6) {
    const auto view = [](const std::string& body, const std::string& name) {
        return firstError(
                   "    using var c := new CancellationTokenSource();\n"
                   "    using var xs := new OwningArray<CancellationTokenSource>();\n"
                   "    xs.Add(new CancellationTokenSource());\n" + body)
                   .find("a reference to a built-in type's method through `" +
                         name + "` is not yet supported") != std::string::npos;
    };
    BEZEL_EXPECT_EQ(
        run("    using var xs := new OwningArray<CancellationTokenSource>();\n"
            "    xs.Add(new CancellationTokenSource());\n"
            "    for var d in xs do var f: () -> () := d.Cancel; f(); end for;\n"
            "    Console.WriteLine(xs[0].IsCancellationRequested);\n"),
        "True\n");
    BEZEL_EXPECT_TRUE(
        view("    var d := c; var g := lambda() => do\n"
             "      var f: () -> () := d.Cancel; f(); end;\n",
             "d"));
    const std::string two =
        "    using var a := new CancellationTokenSource();\n"
        "    using var b := new CancellationTokenSource();\n";
    BEZEL_EXPECT_TRUE(
        firstError(two + "    var f: () -> () := (if true then a else b).Cancel;\n")
            .find("is not yet supported over this receiver") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError(two + "    var f: () -> () := lambda() => do end;\n"
                         "    f := (if true then a.Cancel else f);\n")
            .find("is not yet supported as the value of an arm") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(
        firstError("",
                   "class C\n"
                   "  static method Mk(): owned Array<() -> ()>\n"
                   "    using var c := new CancellationTokenSource();\n"
                   "    return [c.Cancel];\n"
                   "  end Mk;\n")
            .find("is not yet supported as an element of a collection "
                  "literal") != std::string::npos);
    // From the owner, a parameter, a field or an element read in place the
    // reference is formed.
    BEZEL_EXPECT_EQ(
        run("    using var c := new CancellationTokenSource();\n"
            "    using var xs := new OwningArray<CancellationTokenSource>();\n"
            "    xs.Add(new CancellationTokenSource());\n"
            "    using var q := new Q();\n"
            "    var f: () -> () := xs[0].Cancel; var g: () -> () := q.S.Cancel;\n"
            "    f(); g(); C.Of(c);\n"
            "    Console.WriteLine(xs[0].IsCancellationRequested);\n"
            "    Console.WriteLine(q.S.IsCancellationRequested);\n"
            "    Console.WriteLine(c.IsCancellationRequested);\n",
            "class Q\n"
            "  public owned S: CancellationTokenSource := new CancellationTokenSource();\n"
            "end Q;\n"
            "class C\n"
            "  static method Of(p: CancellationTokenSource)\n"
            "    var h: () -> () := p.Cancel; h();\n"
            "  end Of;\n"),
        "True\nTrue\nTrue\n");
}

// A span borrows its source and nothing follows the borrow through a function
// value, so a reference with a span as receiver or result is refused; called
// after the source ended it read freed memory.
BEZEL_TEST(codegen_builtin_method_reference_10910,
           span_receiver_or_result_refused_spec_27_6) {
    const std::string text = "whose receiver or result is a span, is not yet "
                             "supported (#10910)";
    for (const char* body :
         {"  static method Mk(i: int): () -> ReadOnlyStringSpan\n"
          "    var s := \"abc\" + i.ToString(); return s.AsSpan;\n"
          "  end Mk;\n",
          "  static method Mk(i: int): (char) -> bool\n"
          "    var s := \"abc\" + i.ToString(); var p := s.AsSpan();\n"
          "    return p.Contains;\n  end Mk;\n"})
        BEZEL_EXPECT_TRUE(firstError("", std::string("class C\n") + body)
                              .find(text) != std::string::npos);
}
