// Fix-forward rows for F9, #1394 (stdlib §7.1, v0.360): the `Stream`-typed
// receiver's `Read`/`Write` call SHAPES, and a generic `Stream` subclass
// reached through a `Stream` receiver. Each row is the review's probe
// (r43-rev-c118 p18, p20, p21, p22, p05), and each is red on daa9410b4.
//
// stdlib §7.1 declares, on `Stream`, exactly
//
//   public abstract method Read(buffer: Array<byte>, offset: int, count: int): int;
//   public abstract method Write(buffer: Array<byte>, offset: int, count: int);
//   public method Read(buffer: Span<byte>): int;
//   public method Write(buffer: ReadOnlySpan<byte>);
//
// so a `Read` of any other shape (no argument, two, four, or a lone
// non-span argument) names no member of `Stream`: it is a compile-time
// error. On daa9410b4 each of these compiled and the call returned a
// fabricated 0.
//
// §7.1 "User code may derive from `Stream`" admits a generic subclass. On
// daa9410b4 a `Stream`-typed receiver bound to one compiled and then hit an
// `abort()` edge (exit 134). The row accepts either a correct run (prints
// 4) or a compile-time refusal naming `G`; it rejects a run-time trap.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "support/test_data_paths.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// `body` inside `Main` of class C, with an 8-byte-capable FileStream `f`
// bound as the `Stream`-typed `s`, and a 4-Count byte array `b`.
std::string shapeProg(const std::string& tag, const std::string& stmt) {
    return std::string(
               "module M; import System.IO; "
               "class C "
               "  public static method Main(): int "
               "    using var f := new FileStream(\"@DATA@/bzt1394f_") +
           tag +
           ".bin\", FileMode.Create, FileAccess.ReadWrite); "
           "    var s: Stream := f; "
           "    using var b := new Array<byte>(4, byte(0)); "
           "    " + stmt + " "
           "    return 0; "
           "  end Main; "
           "end C; ";
}

// True when the program is REJECTED at compile time by the §7.1 shape
// diagnostic: an Error naming `Stream.Read` and its two declared shapes, and
// not the generic "no dispatch arm emitted any code" backstop.
bool rejectedAsNoSuchShape(const std::string& program) {
    auto r = runAot(bezel::test::spliceDataPaths(program, "bzt1394f"));
    if (r.ran) return false;
    bool sawNeedle = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("no dispatch arm emitted any code") != std::string::npos)
            return false;
        if (d.message.find("`Stream.Read` takes `(buffer: Array<byte>, offset: "
                           "int, count: int)` or `(buffer: Span<byte>)`") !=
            std::string::npos)
            sawNeedle = true;
    }
    return sawNeedle;
}

}  // namespace

// p18: two arguments. §7.1 has no `Read(buffer, offset)`.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_read_with_two_arguments_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedAsNoSuchShape(
        shapeProg("p18", "var n := s.Read(b, 0); Console.WriteLine(n);")));
}

// p20: no argument. §7.1 has no `Read()` on `Stream`.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_read_with_no_argument_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedAsNoSuchShape(
        shapeProg("p20", "var n := s.Read(); Console.WriteLine(n);")));
}

// p21: four arguments. §7.1's windowed form takes exactly three.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_read_with_four_arguments_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedAsNoSuchShape(
        shapeProg("p21", "var n := s.Read(b, 0, 4, 5); Console.WriteLine(n);")));
}

// p22: one argument that is not a span. §7.1's one-argument form takes a
// `Span<byte>`.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_read_of_a_lone_int_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedAsNoSuchShape(
        shapeProg("p22", "var n := s.Read(42); Console.WriteLine(n);")));
}

// p05: a generic user subclass bound to a `Stream` receiver; the windowed
// `Write` must reach `G<int>`'s override (prints 4) or be refused at compile
// time with its diagnostic, never compile to a run-time trap.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_bound_to_a_generic_subclass_never_traps) {
    const std::string program =
        "module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    using var g := new G<int>(); "
        "    var s: Stream := g; "
        "    using var a := new Array<byte>(4, byte(1)); "
        "    s.Write(a, 0, 4); "
        "    Console.WriteLine(g.wrote); "
        "    return 0; "
        "  end Main; "
        "end C; "
        "public class G<T>: Stream "
        "  public wrote: int := 0; "
        "  public override property CanRead: bool => true; "
        "  public override property CanWrite: bool => true; "
        "  public override property CanSeek: bool => true; "
        "  public override method Read(buffer: Array<byte>, offset: int, count: int): int => 0; "
        "  public override method Write(buffer: Array<byte>, offset: int, count: int) "
        "    wrote += count; "
        "  end Write; "
        "  public override method Flush() "
        "  end Flush; "
        "  public override method Seek(offset: long, origin: SeekOrigin): long => offset; "
        "  public override property Length: long => 0L; "
        "  public override property Position: long "
        "    get => 0L; "
        "    set => do end; "
        "  end; "
        "end G; ";
    auto r = runAotChecked(program);
    if (r.ran) {
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n"));
        return;
    }
    bool refused = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("`Stream.Write` on a `Stream`-typed receiver cannot yet "
                           "dispatch to the generic `Stream` subclass `G`") !=
                std::string::npos &&
            d.message.find("implementation limit (#9641)") != std::string::npos)
            refused = true;
    BEZEL_EXPECT_TRUE(refused);
}

// ---------------------------------------------------------------------------
// Fix-forward 2 rows (review r43-rev-c128-f9-ff1, F3 and F4): the
// three-argument form's arguments are BOUND and CHECKED.
//
// On `Stream`, stdlib §7.1 declares
//
//   public abstract method Read(buffer: Array<byte>, offset: int, count: int): int;
//
// Spec §22.5 (v0.360): "Named arguments may appear in any order after
// positional arguments. Each supplied argument binds exactly one parameter";
// spec §5.1: an argument must convert implicitly to its parameter's type.
// Each row is red on the F9 fix-forward-1 tip: F4's rows printed `0 0` (the
// arguments were lowered by position), F3's compiled and printed `0`.
// ---------------------------------------------------------------------------

namespace {

// A user `Stream` subclass holding up to 1024 bytes (the review's `Mem`).
const char* kMemClass =
    "public class Mem: Stream "
    "  private owned _data: Array<byte> := new Array<byte>(1024, byte(0)); "
    "  private _len: int := 0; "
    "  private _pos: int := 0; "
    "  public override property CanRead: bool => true; "
    "  public override property CanWrite: bool => true; "
    "  public override property CanSeek: bool => true; "
    "  public override method Read(buffer: Array<byte>, offset: int, count: int): int "
    "    var n := 0; "
    "    while n < count and _pos < _len do "
    "      buffer[offset + n] := _data[_pos]; _pos += 1; n += 1; "
    "    end; "
    "    return n; "
    "  end Read; "
    "  public override method Write(buffer: Array<byte>, offset: int, count: int) "
    "    var i := 0; "
    "    while i < count do "
    "      _data[_len] := buffer[offset + i]; _len += 1; i += 1; "
    "    end; "
    "  end Write; "
    "  public override method Flush() "
    "  end Flush; "
    "  public override method Seek(offset: long, origin: SeekOrigin): long "
    "    _pos := int(offset); "
    "    return offset; "
    "  end Seek; "
    "  public override property Length: long => long(_len); "
    "  public override property Position: long "
    "    get => long(_pos); "
    "    set => do _pos := int(value); end; "
    "  end; "
    "end Mem; ";

// `s: Stream` bound to `Mem` (memStream) or to a FileStream, holding 4 bytes
// of value 7 at position 0, then `readStmt` on `s` into the 4-Count `b`,
// printing `n` and `b[0]`.
std::string filledStreamProg(bool memStream, const std::string& tag,
                             const std::string& readStmt) {
    std::string open = memStream
        ? std::string("    using var m := new Mem(); "
                      "    var s: Stream := m; ")
        : std::string("    using var m := new FileStream(\"@DATA@/bzt1394g_") +
              tag +
              ".bin\", FileMode.Create, FileAccess.ReadWrite); "
              "    var s: Stream := m; ";
    return std::string("module M; import System.IO; "
                       "class C "
                       "  public static method Main(): int ") +
           open +
           "    using var a := new Array<byte>(4, byte(7)); "
           "    m.Write(a, 0, 4); "
           "    m.Seek(0L, SeekOrigin.Begin); "
           "    using var b := new Array<byte>(4, byte(0)); "
           "    " + readStmt + " "
           "    Console.WriteLine(n); "
           "    Console.WriteLine(int(b[0])); "
           "    return 0; "
           "  end Main; "
           "end C; " +
           (memStream ? std::string(kMemClass) : std::string());
}

// True when the program is rejected at compile time by the §5.1 argument
// check naming the `offset` parameter of `Stream.Read`, and not by the
// generic "no dispatch arm emitted any code" backstop.
bool rejectedAsBadOffset(const std::string& program) {
    auto r = runAot(bezel::test::spliceDataPaths(program, "bzt1394g"));
    if (r.ran) return false;
    bool sawNeedle = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("no dispatch arm emitted any code") != std::string::npos)
            return false;
        if (d.message.find("argument `offset` to call to `Stream.Read`") !=
            std::string::npos)
            sawNeedle = true;
    }
    return sawNeedle;
}

}  // namespace

// q12 (F4): named arguments in reverse order on a `Stream` bound to a user
// subclass. §22.5 binds each by name, so the override reads 4 bytes.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_named_reordered_read_binds_by_name_on_a_user_subclass) {
    auto r = runAotChecked(filledStreamProg(
        true, "q12",
        "var n := s.Read(count := 4, offset := 0, buffer := b);"));
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n7\n"));
}

// q12b (F4): the same call on a `Stream` bound to a FileStream.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_named_reordered_read_binds_by_name_on_a_filestream) {
    auto r = runAotChecked(bezel::test::spliceDataPaths(
        filledStreamProg(false, "q12b",
                         "var n := s.Read(count := 4, offset := 0, buffer := b);"),
        "bzt1394g"));
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n7\n"));
}

// q02e (F3): a `string` offset on a `Stream` bound to a FileStream holding 4
// bytes. §5.1 gives `string` no implicit conversion to `int`.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_read_with_a_string_offset_is_rejected_on_a_filestream) {
    BEZEL_EXPECT_TRUE(rejectedAsBadOffset(filledStreamProg(
        false, "q02e", "var n := s.Read(b, \"x\", 4);")));
}

// q02f (F3): the same call on a `Stream` bound to a user subclass.
BEZEL_TEST(stream_shape_ff_1394_7_1, stream_receiver_read_with_a_string_offset_is_rejected_on_a_user_subclass) {
    BEZEL_EXPECT_TRUE(rejectedAsBadOffset(filledStreamProg(
        true, "q02f", "var n := s.Read(b, \"x\", 4);")));
}
