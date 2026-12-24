// narrow #11323 (§37.4, §29.2, §22.4, §30.3, §36.5 rows 1 and 4, v0.376): the
// return slot of an untargeted lambda is `owned` also when its body returns a
// local that received its value by another way than an initializer or an
// assignment, or the `Result` of an `OwningTask<T>`.
//
// §37.4 lists the owned locals, among them "an owned iteration variable
// (§29.2), an `out owned` recipient". §30.3: reading `Result` of an
// `OwningTask<T>` "transfers ownership of the result to the reader".
//
// On the base the record of what a local holds saw declarations and
// assignments only, and the shared producer predicate had no arm for `Result`
// or for `as`, and read rows 2 and 3 of §36.5 for the `Task` family only. So
// the inferred slot of these bodies was plain: every call leaked its `W`, and
// the same bodies were accepted at a written plain slot.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

std::string program(const std::string& body) {
    return "module M;\n"
           "import System.Threading.Tasks;\n"
           "public class W\n"
           "  public N: int := 1;\n"
           "end W;\n"
           "public class Program\n"
           "  public static method Ot(out owned a: W)\n"
           "    a := new W();\n"
           "  end Ot;\n"
           "  public static method OtA(out owned a: Array<int>)\n"
           "    a := new Array<int>(3, 1);\n"
           "  end OtA;\n"
           "  public static method It(): IEnumerable<int>\n"
           "    yield return 1;\n"
           "  end It;\n"
           "  public static async method Owning(): OwningTask<W>\n"
           "    return new W();\n"
           "  end Owning;\n"
           "  public static method Main(): int\n"
           "    var n := 0;\n"
           "    for var i in 0..<200 do\n" +
           body +
           "    end for;\n"
           "    Console.WriteLine(n);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectRunsClean(const std::string& body, const std::string& out) {
    const JitResult r = bezel::test::runAotChecked(program(body));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "AddressSanitizer"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "LeakSanitizer"));
}

// A queue that holds one `W`, and the body that takes it out.
const char* const kQueue =
    "      using var qu := new OwningQueue<W>();\n"
    "      qu.Enqueue(new W());\n";
const char* const kTryDequeueBody =
    "do\n"
    "        if qu.TryDequeue(out var d) then return d!; end if;\n"
    "        throw new Exception(\"none\");\n      end;\n";
// An owning array that holds one `W`, and the body that drains it.
const char* const kOwningArray =
    "      using var ws := new OwningArray<W>();\n"
    "      ws.Add(new W());\n";
const char* const kDrainBody =
    "do\n"
    "        for var x in ws.Drain() do return x; end for;\n"
    "        throw new Exception(\"none\");\n      end;\n";

}  // namespace

// §37.4: the recipient of an `out owned` argument is an owned local, at a
// declared callee (inline `out var`, and a local declared before) and at a
// built-in one (`TryDequeue`). Red on the base: each call leaked its `W`.
BEZEL_TEST(lambda_inferred_owned_slot_11323, out_owned_recipient_37_4) {
    expectRunsClean(
        std::string(kQueue) +
            "      var f1 := lambda() => do Program.Ot(out var q); return q; end;\n"
            "      var f2 := lambda() => do\n"
            "        var p: Array<int>;\n"
            "        Program.OtA(out p);\n"
            "        return p;\n      end;\n"
            "      var f3 := lambda() => " +
            kTryDequeueBody +
            "      using var c1 := f1();\n"
            "      var c2 := f2();\n"
            "      using var c3 := f3();\n"
            "      n := n + c1.N + c2.Count + c3.N;\n",
        "1000\n");
}

// §37.4: the iteration variable of a loop over an owning iterable is an owned
// local. Red on the base: the call leaked its `W`.
BEZEL_TEST(lambda_inferred_owned_slot_11323, owned_iteration_variable_37_4) {
    expectRunsClean(std::string(kOwningArray) + "      var f := lambda() => " +
                        kDrainBody +
                        "      using var c := f();\n"
                        "      n := n + c.N;\n",
                    "200\n");
}

// §36.5 row 1: the same body at a WRITTEN `owned` slot supplies what the slot
// asks for. Red on the base, which refused it ("a borrow cannot be returned as
// an `owned` value").
BEZEL_TEST(lambda_inferred_owned_slot_11323,
           owned_iteration_variable_at_a_written_owned_slot_36_5) {
    expectRunsClean(std::string(kOwningArray) +
                        "      var f: () -> owned W := lambda() => " + kDrainBody +
                        "      using var c := f();\n"
                        "      n := n + c.N;\n",
                    "200\n");
}

// §30.3: the `Result` of an `OwningTask<T>` is handed to its reader. Red on the
// base: the call leaked its `W`.
BEZEL_TEST(lambda_inferred_owned_slot_11323, owning_task_result_30_3) {
    expectRunsClean("      var t := Program.Owning();\n"
                    "      var f := lambda() => t.Result;\n"
                    "      using var c := f();\n"
                    "      n := n + c.N;\n",
                    "200\n");
}

// §36.5 row 4: at a written plain slot each of these bodies hands over a value
// that no caller disposes. Red on the base, which accepted all four.
BEZEL_TEST(lambda_inferred_owned_slot_11323,
           handed_over_at_a_plain_slot_is_rejected_36_5) {
    for (const std::string& body :
         {std::string("      var f: () -> W := lambda() => do\n"
                      "        Program.Ot(out var q);\n"
                      "        return q;\n      end;\n"),
          std::string(kOwningArray) + "      var f: () -> W := lambda() => " +
              kDrainBody,
          std::string("      var t := Program.Owning();\n"
                      "      var f: () -> W := lambda() => t.Result;\n"),
          std::string("      var f: () -> W := lambda() => (new W() as W)!;\n")}) {
        const JitResult r = bezel::test::runAot(
            program(body + "      n := n + f().N;\n"));
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            r, "a lambda body's return path produces a fresh owned value"));
    }
}

// §36.5 rows 2 and 3: a call of a method whose declared type is one of the
// eight iterable heads mints its frame, as a call of the `Task` family does.
// Red on the base: the predicate read the `Task` family only, so the lambda
// compiled and every call leaked its frame.
BEZEL_TEST(lambda_inferred_owned_slot_11323,
           iterator_frame_at_a_plain_object_slot_is_rejected_36_5) {
    const JitResult r = bezel::test::runAot(
        program("      var f: () -> Object := lambda() => Program.It();\n"
                "      _ := f();\n"
                "      n := n + 1;\n"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "a lambda body's return path produces a fresh owned value"));
}

// Control (green on the base): the variable of a loop over an owning collection
// that is not drained is a borrow of the element, so the slot stays plain and
// the `using var` disposes nothing. A fix that takes the variable of every loop
// over an owning collection for an owned local frees the element twice.
BEZEL_TEST(lambda_inferred_owned_slot_11323,
           borrowed_iteration_variable_still_lends_37_4) {
    expectRunsClean(std::string(kOwningArray) +
                        "      var f := lambda() => do\n"
                        "        for var x in ws do return x; end for;\n"
                        "        throw new Exception(\"none\");\n      end;\n"
                        "      using var c := f();\n"
                        "      n := n + c.N;\n",
                    "200\n");
}
