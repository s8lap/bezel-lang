// Runtime — issue #9959 / stdlib §2.14, §2.15 (docs revision v0.361).
//
// THE DEFECT.  `HasMoreElements()` is the end-of-container probe for the
// INNERMOST open container — an OBJECT or an array — in every format
// (stdlib §2.14's `IDeserializer` surface; §2.15's JSON mapping; spec §9.8).
// The JSON runtime's probe peeked for `]` ONLY, so inside a JSON object it
// answered `true` UNCONDITIONALLY — even for `{}` — and a hand-written
// object reader could not be written at all:
//
//     while d.HasMoreElements() do
//       var name := d.ReadFieldName();
//       ...
//     end;
//
// never ended, and the name read at the closing `}` returned a NULL, which
// §2.14's non-nullable `method ReadFieldName(): string;` cannot represent
// (the predecessor lane measured a SEGV when the program used the name).
//
// THE RULING (the issue's last comment, 2026-12-01 23:14, reading B):
// "HasMoreElements() is the end-of-container probe for the innermost open
// container, object or array, in every format.  JSON answers it at the
// closing `}` as it does at `]`.  …  Calling ReadFieldName() when
// HasMoreElements() would answer false, at the closing `}`, raises
// SerializationException naming the construct ('the object ended; check
// HasMoreElements() before ReadFieldName()').  …  No member is added."
//
// THE FIX (src/runtime/bezel_runtime_serialization.cpp):
//   * `bz_binder_has_more_elements` answers for the innermost open container:
//     an object answers false at its closing `}` (and at a trailing comma
//     before it), an array answers false at its closing `]` exactly as
//     before.  The binder now records the KINDS of the open containers
//     (`json_ctr_kind`), because `in_object` cannot answer the question (it
//     is still true inside an array nested in an object).
//   * `bz_binder_read_field_name` raises a SerializationException naming the
//     construct at the closing `}` instead of returning a null.
// No API is added and the BINARY format is untouched.
//
// MEASURED on the base (`r30-c1` @ c91c34b3a), the issue's own repro
// (docs/research/ergonomics-study/programs/t25-json-read/v2.bzl, the
// tolerant variant) exited 70 with
//   "Unexpected JSON token in skip (§2.15) at line 1, column 34";
// after the fix it prints the study's expected output "items 2 total 6.5".
//
// THE LEAK CAVEAT.  The agent path's field-NAME strings are runtime-produced
// strings that the compiler treats as BORROWS (§28.9's call-result rule), so
// they are never released: the tracked #8290 family ("the string returned by
// Queue<string>.Dequeue() … bound to a local is never released"), which this
// lane's predecessor measured on this very path.  A `runAotChecked` row
// would therefore fail on that pre-existing leak, so the rows below run on
// `runAot` (the strict behavioural oracle: stdout + exit code) and the
// ASan leg (crash / use-after-free / out-of-bounds) runs on
// `runAotCheckedLenient`, which is the leak-blind ASan oracle the
// neighbouring rows use for the known-leaky shapes.
//
// The rows are RED on the base: on `r30-c1` the object probe answers true at
// the closing `}`, so the reader runs one iteration too many and the program
// dies on the read past the last member (exit 70 / a fault), and the
// misuse row sees no exception at all.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotCheckedLenient;

namespace {

// stdlib §2.15: the concrete formats need the explicit import.
const char* kImport = "import System.Serialization; ";

// The hand-written object reader the ruling makes expressible: the loop is
// driven by `HasMoreElements()` and the member's name by `ReadFieldName()`.
// The member's VALUE is read as an int, so the reader needs no schema and no
// `SkipValue()` (which §2.15's unknown-field policy reserves for a member
// that matches no declared component).
const char* kReader =
    "  using var d := new JsonDeserializer(%s); "
    "_ := d.BeginObject(); "
    "var n := 0; "
    "while d.HasMoreElements() do "
    "  var name := d.ReadFieldName(); "
    "  var v := d.ReadInt(); "
    "  n := n + 1; "
    "  Console.WriteLine($\"{name}={v}\"); "
    "end; "
    "d.EndObject(); "
    "Console.WriteLine($\"fields {n}\"); "
    "return (if n = %d then 0 else 1); ";

std::string readerProgram(const char* json, int members) {
    char buf[4096];
    snprintf(buf, sizeof(buf), kReader, json, members);
    return std::string("module M; ") + kImport +
           "class C public static method Main(): int " + buf + "end Main; end C;";
}

}  // namespace

// ===========================================================================
// THE RULING'S NAMED REGRESSION TEST: the ergonomics study's own program
// for task t25-json-read, verbatim
// (docs/research/ergonomics-study/programs/t25-json-read/v2.bzl), run
// against the study task's expected output
// (docs/research/ergonomics-study/tasks/t25-json-read.md: "print `items 2
// total 6.5`").
//
// The program is the hand-driven reader the ruling makes expressible: an
// array of objects of unknown shape, each object read member by member
// under `HasMoreElements()` / `ReadFieldName()`.  On the base it exits 70
// with "Unexpected JSON token in skip (§2.15) at line 1, column 34" — the
// reader ran one member too many at the object's closing '}' — and after the
// fix it prints the task's expected output.
// stdlib §2.14, §2.15 (v0.361).
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           the_ergonomics_study_program_t25_json_read_spec_2_14_2_15) {
    JitResult r = runAot(R"BZ(module Json.Read;

import System.Serialization;

public class Program
  public static method Main()
    const text := "[{\"id\":1,\"price\":2.5,\"extra\":true},{\"id\":2,\"price\":4.0}]";
    // strict by default: SkipValue on an unknown field raises; opt in to tolerance (all five options required).
    using var d := new JsonDeserializer(text, new JsonOptions(false, 2, false, true, 64));
    var count := 0;
    var total := 0.0;
    _ := d.BeginArray();
    while d.HasMoreElements() do
      _ := d.BeginObject();
      while d.HasMoreElements() do
        var name := d.ReadFieldName();
        case name of
          "id" => _ := d.ReadInt(),
          "price" => total += d.ReadFloat(),
          _ => d.SkipValue()
        end;
      end;
      d.EndObject();
      count++;
    end;
    d.EndArray();
    Console.WriteLine($"items {count} total {total}");
  end Main;
end Program;)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The task's expected output (docs/research/ergonomics-study/tasks/
    // t25-json-read.md).
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("items 2 total 6.5\n"));
}

// ===========================================================================
// The issue's own shape, over ZERO members: the reader's loop must not run
// at all, and the program must reach its own `EndObject()`.
// stdlib §2.14, §2.15 (v0.361).
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_reader_over_zero_members_spec_2_14_2_15) {
    JitResult r = runAot(readerProgram("\"{}\"", 0));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("fields 0\n"));
}

// ===========================================================================
// ONE member: the loop runs exactly once.
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_reader_over_one_member_spec_2_14_2_15) {
    JitResult r = runAot(readerProgram("\"{\\\"a\\\":1}\"", 1));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("a=1\nfields 1\n"));
}

// ===========================================================================
// THREE members: the loop runs exactly three times — it ends at the object's
// closing '}', not one member too many.
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_reader_over_three_members_spec_2_14_2_15) {
    JitResult r = runAot(readerProgram("\"{\\\"a\\\":1,\\\"b\\\":2,\\\"c\\\":3}\"", 3));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("a=1\nb=2\nc=3\nfields 3\n"));
}

// ===========================================================================
// A NESTED object: the inner object is the innermost open container while
// it is being read, so the inner loop is driven by the same probe — and the
// outer loop resumes correctly once the inner object is closed.
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_reader_over_a_nested_object_spec_2_14_2_15) {
    JitResult r = runAot(
        std::string("module M; ") + kImport +
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"a\\\":{\\\"b\\\":1}}\"); "
        "_ := d.BeginObject(); "
        "var outer := 0; "
        "var inner := 0; "
        "while d.HasMoreElements() do "
        "  var name := d.ReadFieldName(); "
        "  Console.WriteLine($\"outer {name}\"); "
        "  _ := d.BeginObject(); "
        "  while d.HasMoreElements() do "
        "    var iname := d.ReadFieldName(); "
        "    var v := d.ReadInt(); "
        "    inner := inner + 1; "
        "    Console.WriteLine($\"{iname}={v}\"); "
        "  end; "
        "  d.EndObject(); "
        "  outer := outer + 1; "
        "end; "
        "Console.WriteLine($\"outer {outer} inner {inner}\"); "
        "return (if outer = 1 and inner = 1 then 0 else 1); "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("outer a\nb=1\nouter 1 inner 1\n"));
}

// ===========================================================================
// The MISUSE: `ReadFieldName()` where `HasMoreElements()` would answer false
// — at the object's closing '}' — raises a SerializationException naming the
// construct (the ruling's diagnostic half).  On the base it returned a null
// and no exception was raised at all.
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           read_field_name_at_the_object_end_raises_spec_2_14_2_15) {
    JitResult r = runAot(
        std::string("module M; ") + kImport +
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"a\\\":1}\"); "
        "_ := d.BeginObject(); "
        "  var name := d.ReadFieldName(); "
        "  _ := d.ReadInt(); "
        "  try "
        "    _ := d.ReadFieldName(); "
        "    Console.WriteLine(\"no exception\"); "
        "  catch var e: SerializationException => Console.WriteLine($\"caught {e.Message}\"); "
        "  end; "
        "  return 0; "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The message names the construct and the remedy (the ruling's wording).
    // The comparison stops before the "(§2.15)" suffix: an exception message
    // read through the `Message` property mangles every non-ASCII character
    // (the "§" arrives as two Latin-1 bytes re-encoded as UTF-8) — the
    // PRE-EXISTING, tracked #8157, which mangles the unchanged "Unknown field
    // in JSON input (§2.15)" message the same way.
    BEZEL_EXPECT_TRUE(r.stdoutText.find(
        "caught The JSON object ended; check HasMoreElements() before ReadFieldName()") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("no exception") == std::string::npos);
}

// ===========================================================================
// The object's TRAILING COMMA (stdlib §2.15's JsonOptions.
// AllowTrailingCommas): the object has ended at the comma, so the probe must
// answer false there too — the legal text `{"a":1,}` is read to its end and
// `EndObject()` consumes the comma.  On the base the probe answered true at
// the comma and the reader ran one iteration too many.
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_reader_over_a_trailing_comma_spec_2_15) {
    JitResult r = runAot(
        std::string("module M; ") + kImport +
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"a\\\":1,}\", "
        "    new JsonOptions(false, 2, true, false, 64)); "
        "_ := d.BeginObject(); "
        "var n := 0; "
        "while d.HasMoreElements() do "
        "  var name := d.ReadFieldName(); "
        "  var v := d.ReadInt(); "
        "  n := n + 1; "
        "  Console.WriteLine($\"{name}={v}\"); "
        "end; "
        "d.EndObject(); "
        "Console.WriteLine($\"fields {n}\"); "
        "return (if n = 1 then 0 else 1); "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("a=1\nfields 1\n"));
}

// ===========================================================================
// The same trailing comma WITHOUT the option: it stays malformed input, and
// the fault that reports it is the object's own ("Trailing comma in JSON
// object"), not the read past the last member.  On the base the reader died
// one step earlier, with "Expected ',' or ':' before a JSON value".
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_trailing_comma_stays_malformed_spec_2_15) {
    JitResult r = runAot(
        std::string("module M; ") + kImport +
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"a\\\":1,}\", "
        "    new JsonOptions(false, 2, false, false, 64)); "
        "_ := d.BeginObject(); "
        "var n := 0; "
        "try "
        "  while d.HasMoreElements() do "
        "    var name := d.ReadFieldName(); "
        "    var v := d.ReadInt(); "
        "    n := n + 1; "
        "    Console.WriteLine($\"{name}={v}\"); "
        "  end; "
        "  d.EndObject(); "
        "  Console.WriteLine($\"fields {n}\"); "
        "catch var e: SerializationException => Console.WriteLine($\"caught {e.Message}\"); "
        "end; "
        "return 0; "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("Trailing comma in JSON object") !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("fields ") == std::string::npos);
}

// ===========================================================================
// The ASan leg: the same reader, 200x, under the leak-blind ASan oracle
// (`runAotCheckedLenient` — see the file header: the agent path's
// runtime-produced field names leak under the tracked #8290 rule, so the
// leak check cannot be on).  The leg checks that the reader neither crashes
// nor corrupts the heap over many iterations, and that the loop's member
// count is exactly the object's.
// ===========================================================================
BEZEL_TEST(json_has_more_elements_object_9959,
           object_reader_200x_asan_leg_spec_2_14_2_15) {
    JitResult r = runAotCheckedLenient(
        std::string("module M; ") + kImport +
        "class C public static method Main(): int "
        "  var total: long := 0; "
        "  for var i in 0..<200 do "
        "    using var d := new JsonDeserializer(\"{\\\"a\\\":1,\\\"b\\\":2,\\\"c\\\":3}\"); "
        "    _ := d.BeginObject(); "
        "    var n := 0; "
        "    while d.HasMoreElements() do "
        "      var name := d.ReadFieldName(); "
        "      var v := d.ReadInt(); "
        "      n := n + 1; "
        "      total := total + v + name.Length; "
        "    end; "
        "    d.EndObject(); "
        "    if n <> 3 then return 1; end; "
        "  end; "
        "  Console.WriteLine($\"total {total}\"); "
        "  return (if total = 1800 then 0 else 1); "
        "end Main; end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations x (1 + 2 + 3 values + the three one-character names).
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("total 1800\n"));
}
