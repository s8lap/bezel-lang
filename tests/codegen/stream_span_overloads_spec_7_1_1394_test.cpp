// Milestone step 1 (spec-derived tests) for ergonomics feature F9, #1394:
// the `Stream` span `Read`/`Write` overloads and the windowed-form Count-window
// guards of stdlib §7.1 (v0.360), on every declared receiver type.
//
// WHAT stdlib §7.1 DECLARES, ON `Stream` ITSELF (the abstract base):
//
//   public abstract method Read(buffer: Array<byte>, offset: int, count: int): int;
//   public abstract method Write(buffer: Array<byte>, offset: int, count: int);
//   public method Read(buffer: Span<byte>): int;            // fixed base implementation
//   public method Write(buffer: ReadOnlySpan<byte>);         // fixed base implementation
//
// so all four are legal on a `Stream`-typed receiver; there is no
// "methods on abstract `Stream`" hazard for these members. Declared receiver
// types: `Stream` (a `Stream`-typed binding, whatever it holds), `FileStream`
// (§7.2, the only library subclass) and a USER subclass (§1 *Extensibility*,
// §7.1 "User code may derive from `Stream`"). The `FileStream`-typed receiver
// already has its own file, tests/codegen/filestream_span_overloads_1394_test.cpp
// (green, NOT repeated here); the residual of #1394 (r42 recheck) is the
// `Stream`-typed receiver, and the user subclass, which draws
// "call to `Write`: required parameter `offset` is not supplied".
//
// SPAN FAMILY. §7.1 spells the span overloads over `Span<byte>` /
// `ReadOnlySpan<byte>`, the BUFFER-backed pair of §4.14 (`OwningBuffer<byte>`
// .AsSpan()/.AsReadOnlySpan()). §4.15: "a method that takes `Span<T>` does not
// accept `ArraySpan<T>` and vice versa", and §4.14 (AsReadOnly): "Bezel has no
// implicit record-to-record conversions", so a `Span<byte>` argument to
// `Write(ReadOnlySpan<byte>)` needs `.AsReadOnly()`. Every positive row below
// therefore passes spans over an `OwningBuffer<byte>`, which is legal on
// either reading of the (open) ArraySpan question in the handback.
//
// Short reads are legal (§7.1 "may return fewer than `count`"), so no row
// asserts an exact `Read` count other than 0 (EOF / zero-length) or a bound
// `1..count`; a row that needs N bytes loops, as the spec's canonical loop does.
//
// Paths are unique per test (@DATA@/bzt1394s_*, a per-process dir, #5230).

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "support/test_data_paths.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

int runChecked(const std::string& program) {
    auto r = runAotChecked(bezel::test::spliceDataPaths(program, "bzt1394s"));
    return r.ran ? r.exitCode : -999;
}

// Helpers shared by every row (members of `class C`).
//   Seed(path, n)  writes the bytes 1..n with the (windowed) FileStream.Write.
//   Fill(d, v)     sets every slot of a byte OwningBuffer to v (a sentinel).
const char* kHelpers =
    "public static method Seed(path: string, n: int) "
    "  using var a := new Array<byte>(n, byte(0)); "
    "  var i := 0; "
    "  while i < n do a[i] := byte(i + 1); i += 1; end; "
    "  using var w := new FileStream(path, FileMode.Create, FileAccess.Write); "
    "  w.Write(a, 0, n); "
    "end Seed; "
    "public static method Fill(d: OwningBuffer<byte>, v: byte) "
    "  var i := 0; "
    "  while i < d.Length do d[i] := v; i += 1; end; "
    "end Fill; ";

// A user subclass of `Stream`: supplies only the abstract members, with the
// windowed Read/Write over a 16-byte store. It declares NO span overload (they
// are fixed base implementations, §7.1 "Override points").
const char* kMem =
    "public class Mem: Stream "
    "  private owned _data: Array<byte> := new Array<byte>(16, byte(0)); "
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
    "  public method Peek(i: int): int => int(_data[i]); "
    "end Mem; ";

// `module M; import System.IO; class C <helpers> Main(): int <body> end Main; end C; [extra]`
std::string prog(const std::string& mainBody, const std::string& extraTypes = "") {
    return std::string("module M; import System.IO; "
                       "class C ") + kHelpers +
           "public static method Main(): int " + mainBody +
           " end Main; end C; " + extraTypes;
}

// An 8-byte file 1..8 opened ReadWrite, bound as `f` (FileStream) and `s`
// (Stream-typed), plus a 4-Count array `b`; runs `stmt` and answers 42 only
// when it raised IndexOutOfRangeException (the distinctive code proves the
// raise happened, not merely that the program died).
std::string guardProg(const std::string& stmt, const std::string& tag) {
    return prog(
        "Seed(\"@DATA@/bzt1394s_" + tag + ".bin\", 8); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_" + tag + ".bin\", "
        "                              FileMode.Open, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(4, byte(0)); "
        "try "
        "  " + stmt + " "
        "  return 0; "
        "catch IndexOutOfRangeException => return 42; "
        "end; ");
}

// True when the program is REJECTED at compile time with an error mentioning
// `needle` and NOT the generic "no dispatch arm emitted any code" backstop
// (which is what an unimplemented member draws today): the row must pin the
// type-mismatch diagnostic, never merely "some error".
bool rejectedAsTypeMismatch(const std::string& program, const std::string& needle) {
    auto r = runAot(bezel::test::spliceDataPaths(program, "bzt1394s"));
    if (r.ran) return false;
    bool sawNeedle = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("no dispatch arm emitted any code") != std::string::npos)
            return false;
        if (d.message.find("required parameter") != std::string::npos) return false;
        if (d.message.find(needle) != std::string::npos) sawNeedle = true;
    }
    return sawNeedle;
}

}  // namespace

// ===========================================================================
// A. Span `Read(buffer: Span<byte>): int` on a `Stream`-typed receiver
//    (stdlib §7.1: "the span overload has [the Read contract] over its own
//    `Length`"; §1 Window parameters: "a span carries its own range").
// ===========================================================================

// §7.1 Read contract: between 1 and the span's Length when data remains; the
// bytes land in the span, in file order.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_read_fills_the_span) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_rd.bin\", 6); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_rd.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var d := new OwningBuffer<byte>(4); Fill(d, byte(9)); "
        "var n := s.Read(d.AsSpan()); "
        "var ok := n >= 1 and n <= 4; "
        "var i := 0; "
        "while i < n do if d[i] <> byte(i + 1) then ok := false; end; i += 1; end; "
        "if ok then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 canonical read loop with the span form: every non-final `Read` returns
// 1..Length, the final one returns 0 (= end), and the bytes read sum to the
// file's contents (1+..+10 = 55 over 10 bytes) whatever the chunking.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_read_loop_terminates_on_zero) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_loop.bin\", 10); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_loop.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var d := new OwningBuffer<byte>(4); "
        "var total := 0; var sum := 0; var bad := false; var steps := 0; "
        "while steps < 100 do "
        "  var n := s.Read(d.AsSpan()); "
        "  if n = 0 then break; end; "
        "  if n < 0 or n > 4 then bad := true; break; end; "
        "  var i := 0; "
        "  while i < n do sum += int(d[i]); i += 1; end; "
        "  total += n; steps += 1; "
        "end; "
        "if not bad and total = 10 and sum = 55 then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 "a zero-length window returns 0 immediately, the one carve-out" over the
// span's own Length: an EMPTY span returns 0 though data remains, and
// consumes nothing (the next full read starts at byte 1).
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_read_of_empty_span_returns_zero_without_consuming) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_empty.bin\", 4); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_empty.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var d := new OwningBuffer<byte>(4); Fill(d, byte(9)); "
        "var z := s.Read(d.AsSpan(0, 0)); "
        "var n := s.Read(d.AsSpan()); "
        "if z = 0 and n >= 1 and d[0] = byte(1) then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 span carries its own range: `Read(d.AsSpan(1, 4))` fills only that
// slice, and "writes into existing elements": the slots outside the slice keep
// their sentinel.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_read_fills_only_the_slice) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_slice.bin\", 6); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_slice.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var d := new OwningBuffer<byte>(8); Fill(d, byte(9)); "
        "var n := s.Read(d.AsSpan(1, 4)); "
        "var ok := n >= 1 and n <= 4 and d[0] = byte(9) and d[5] = byte(9) "
        "          and d[6] = byte(9) and d[7] = byte(9); "
        "var i := 0; "
        "while i < n do if d[1 + i] <> byte(i + 1) then ok := false; end; i += 1; end; "
        "if ok then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 "`0` **iff** the stream is at end" and "`Stream` itself never raises
// `EndOfStreamException`" (§7.1, §7.5): at the end the span form returns 0,
// repeatedly, and the windowed form agrees.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_read_at_end_returns_zero_without_raising) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_eof.bin\", 3); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_eof.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "f.Position := f.Length; "
        "using var d := new OwningBuffer<byte>(4); "
        "using var b := new Array<byte>(4, byte(0)); "
        "var a1 := s.Read(d.AsSpan()); "
        "var a2 := s.Read(d.AsSpan()); "
        "var a3 := s.Read(b, 0, 4); "
        "if a1 = 0 and a2 = 0 and a3 = 0 then return 1; end; "
        "return 0; ")), 1);
}

// ===========================================================================
// B. Span `Write(buffer: ReadOnlySpan<byte>)` on a `Stream`-typed receiver
//    (§7.1: "`Write` ... write the entire window or raise"; the span carries
//    its own range; ergonomics-study item B15 shape).
// ===========================================================================

// §7.1: `Write(d.AsReadOnlySpan(2, 3))` writes exactly the three bytes of that
// window: the file is [3,4,5], Length 3 (read back with the windowed Read).
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_write_writes_exactly_the_spans_window) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var d := new OwningBuffer<byte>(6); "
        "var k := 0; while k < 6 do d[k] := byte(k + 1); k += 1; end; "
        "using var f := new FileStream(\"@DATA@/bzt1394s_wr.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "s.Write(d.AsReadOnlySpan(2, 3)); "
        "f.Position := 0L; "
        "using var b := new Array<byte>(8, byte(0)); "
        "var n := s.Read(b, 0, 8); "
        "if f.Length = 3L and n = 3 and b[0] = byte(3) and b[1] = byte(4) "
        "   and b[2] = byte(5) and b[3] = byte(0) then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 "the whole window": the full-buffer span writes all of it, in order.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_write_of_the_full_buffer_writes_every_byte) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var d := new OwningBuffer<byte>(5); "
        "var k := 0; while k < 5 do d[k] := byte(10 + k); k += 1; end; "
        "using var f := new FileStream(\"@DATA@/bzt1394s_wfull.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "s.Write(d.AsReadOnlySpan()); "
        "f.Position := 0L; "
        "using var b := new Array<byte>(5, byte(0)); "
        "var n := s.Read(b, 0, 5); "
        "if f.Length = 5L and n = 5 and b[0] = byte(10) and b[4] = byte(14) "
        "   then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 a span carries its own range, so an EMPTY span is an empty window:
// nothing is written.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_write_of_an_empty_span_writes_nothing) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var d := new OwningBuffer<byte>(4); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_wempty.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "s.Write(d.AsReadOnlySpan(0, 0)); "
        "if f.Length = 0L then return 1; end; "
        "return 0; ")), 1);
}

// §4.14 (AsReadOnly): a writable `Span<byte>` reaches `Write(ReadOnlySpan<byte>)`
// through the explicit `.AsReadOnly()`: the legal spelling must compile and
// write the span's window.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_span_write_takes_a_writable_span_through_as_read_only) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var d := new OwningBuffer<byte>(4); Fill(d, byte(7)); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_wro.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "s.Write(d.AsSpan(1, 2).AsReadOnly()); "
        "if f.Length = 2L then return 1; end; "
        "return 0; ")), 1);
}

// The ergonomics study's t22 program (study item B15, #1394's own repro) through
// a `Stream`-typed receiver: four int32 values (including a negative one) are
// span-written, then span-read back in 4-byte chunks (the loop tops each chunk
// up, since a short read is legal) and decoded; the sum and count match.
BEZEL_TEST(stream_span_1394_7_1, stream_receiver_t22_binary_round_trip) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "var values: Array<int> := [1, 256, -2, 1000000]; "
        "do "
        "  using var fw := new FileStream(\"@DATA@/bzt1394s_t22.bin\", "
        "                                 FileMode.Create, FileAccess.Write); "
        "  var w: Stream := fw; "
        "  using var buf := new OwningBuffer<byte>(4); "
        "  for var v in values do "
        "    buf.AsSpan().WriteInt32LittleEndian(v); "
        "    w.Write(buf.AsReadOnlySpan()); "
        "  end; "
        "end; "
        "using var fr := new FileStream(\"@DATA@/bzt1394s_t22.bin\", "
        "                               FileMode.Open, FileAccess.Read); "
        "var r: Stream := fr; "
        "if fr.Length <> 16L then return 0; end; "
        "using var chunk := new OwningBuffer<byte>(4); "
        "var sum := 0L; var cnt := 0; var steps := 0; "
        "while steps < 10 do "
        "  var got := 0; "
        "  while got < 4 do "
        "    var k := r.Read(chunk.AsSpan(got, 4 - got)); "
        "    if k = 0 then break; end; "
        "    got += k; "
        "  end; "
        "  if got < 4 then break; end; "
        "  sum += chunk.AsReadOnlySpan().ReadInt32LittleEndian(); cnt += 1; steps += 1; "
        "end; "
        "if cnt = 4 and sum = 1000255L then return 1; end; "
        "return 0; ")), 1);
}

// ===========================================================================
// C. The windowed forms on a `Stream`-typed receiver (#1394's recheck repro G
//    and the §7.1 "Windowed-form contract (#1375)" / "Read/write contracts").
// ===========================================================================

// The r42 recheck's repro G, verbatim shape: a `Stream` PARAMETER, a sized
// `Array<byte>(4, 0)`, `Read(b, 0, 4)`. 8 bytes remain, so the read returns
// 1..4 and the first bytes are the file's first bytes.
BEZEL_TEST(stream_window_1394_7_1, stream_receiver_windowed_read_recheck_repro_G) {
    BEZEL_EXPECT_EQ(runChecked(
        "module M; import System.IO; "
        "class C "
        "  public static method G(s: Stream): int "
        "    using var b := new Array<byte>(4, 0); "
        "    var n := s.Read(b, 0, 4); "
        "    if n >= 1 and n <= 4 and b[0] = byte(1) then return n; end; "
        "    return 0; "
        "  end G; "
        "  public static method Main(): int "
        "    using var a := new Array<byte>(8, byte(1)); "
        "    using var w := new FileStream(\"@DATA@/bzt1394s_g.bin\", "
        "                                  FileMode.Create, FileAccess.Write); "
        "    w.Write(a, 0, 8); w.Dispose(); "
        "    using var f := new FileStream(\"@DATA@/bzt1394s_g.bin\", "
        "                                  FileMode.Open, FileAccess.Read); "
        "    var n := G(f); "
        "    if n >= 1 then return 1; end; "
        "    return 0; "
        "  end Main; "
        "end C;") , 1);
}

// §7.1 window `[offset, offset+count)`: `Read(b, 2, 3)` fills only b[2..4]; the
// slots outside the window keep their sentinel ("writes into existing
// elements").
BEZEL_TEST(stream_window_1394_7_1, stream_receiver_windowed_read_fills_only_the_window) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_wrd.bin\", 6); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_wrd.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(8, byte(9)); "
        "var n := s.Read(b, 2, 3); "
        "var ok := n >= 1 and n <= 3 and b[0] = byte(9) and b[1] = byte(9) "
        "          and b[5] = byte(9) and b[6] = byte(9) and b[7] = byte(9); "
        "var i := 0; "
        "while i < n do if b[2 + i] <> byte(i + 1) then ok := false; end; i += 1; end; "
        "if ok then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 "`Read` ... never grows the array": after a read over the full Count the
// array's Count is unchanged.
BEZEL_TEST(stream_window_1394_7_1, stream_receiver_windowed_read_never_grows_the_array) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_grow.bin\", 8); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_grow.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(4, byte(0)); "
        "var n := s.Read(b, 0, b.Count); "
        "if n >= 1 and b.Count = 4 then return 1; end; "
        "return 0; ")), 1);
}

// §7.1: the upper-bound window `[1, 1+3)` over Count 4 is IN range: it reads.
BEZEL_TEST(stream_window_1394_7_1, stream_receiver_windowed_read_at_the_upper_bound_is_in_range) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_ub.bin\", 8); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_ub.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(4, byte(0)); "
        "var n := s.Read(b, 1, 3); "
        "if n >= 1 and n <= 3 and b[0] = byte(0) and b[1] = byte(1) then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 "a zero-length window returns 0 immediately": and consumes nothing.
BEZEL_TEST(stream_window_1394_7_1, stream_receiver_windowed_read_of_a_zero_count_returns_zero_without_consuming) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_z.bin\", 4); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_z.bin\", "
        "                             FileMode.Open, FileAccess.Read); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(4, byte(0)); "
        "var z := s.Read(b, 0, 0); "
        "var n := s.Read(b, 0, 4); "
        "if z = 0 and n >= 1 and b[0] = byte(1) then return 1; end; "
        "return 0; ")), 1);
}

// §7.1 "`Write` ... write the entire window": `Write(a, 1, 3)` writes exactly
// a[1..3], nothing before or after.
BEZEL_TEST(stream_window_1394_7_1, stream_receiver_windowed_write_writes_exactly_the_window) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var a := new Array<byte>(5, byte(0)); "
        "var k := 0; while k < 5 do a[k] := byte(k + 1); k += 1; end; "
        "using var f := new FileStream(\"@DATA@/bzt1394s_ww.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "s.Write(a, 1, 3); "
        "f.Position := 0L; "
        "using var b := new Array<byte>(6, byte(0)); "
        "var n := s.Read(b, 0, 6); "
        "if f.Length = 3L and n = 3 and b[0] = byte(2) and b[1] = byte(3) "
        "   and b[2] = byte(4) and b[3] = byte(0) then return 1; end; "
        "return 0; ")), 1);
}

// ===========================================================================
// D. Count-window guards (§7.1 "Windowed-form contract (#1375)": the window
//    ranges over the buffer's `Count`; out of range raises
//    IndexOutOfRangeException). Each row answers 42 only when the call raised
//    that exception. The buffer's Count is 4 and the file holds 8 bytes, so an
//    UNGUARDED call would read/write out of bounds rather than raise.
// ===========================================================================

#define STREAM_GUARD_ROW(NAME, TAG, STMT)                                          \
    BEZEL_TEST(stream_window_guard_1394_7_1, NAME) {                               \
        BEZEL_EXPECT_EQ(runChecked(guardProg(STMT, TAG)), 42);                     \
    }

// offset + count > Count (1 + 4 > 4).
STREAM_GUARD_ROW(stream_receiver_read_window_past_count_raises, "gr1", "var n := s.Read(b, 1, 4);")
STREAM_GUARD_ROW(stream_receiver_write_window_past_count_raises, "gw1", "s.Write(b, 1, 4);")
// negative offset.
STREAM_GUARD_ROW(stream_receiver_read_negative_offset_raises, "gr2", "var n := s.Read(b, -1, 2);")
STREAM_GUARD_ROW(stream_receiver_write_negative_offset_raises, "gw2", "s.Write(b, -1, 2);")
// negative count.
STREAM_GUARD_ROW(stream_receiver_read_negative_count_raises, "gr3", "var n := s.Read(b, 0, -1);")
STREAM_GUARD_ROW(stream_receiver_write_negative_count_raises, "gw3", "s.Write(b, 0, -1);")
// offset + count overflows int: the window is out of range, it must not wrap.
STREAM_GUARD_ROW(stream_receiver_read_overflowing_window_raises, "gr4", "var n := s.Read(b, 2147483647, 2);")
STREAM_GUARD_ROW(stream_receiver_write_overflowing_window_raises, "gw4", "s.Write(b, 2147483647, 2);")
// offset at Count with a non-empty count.
STREAM_GUARD_ROW(stream_receiver_read_offset_at_count_with_data_raises, "gr5", "var n := s.Read(b, 4, 1);")
STREAM_GUARD_ROW(stream_receiver_write_offset_at_count_with_data_raises, "gw5", "s.Write(b, 4, 1);")

// §7.1 "ranges over the buffer's **`Count`**" (not its Capacity): an array with
// Capacity 16 but Count 2 has window `[0, 3)` out of range.
BEZEL_TEST(stream_window_guard_1394_7_1, stream_receiver_read_window_is_checked_against_count_not_capacity) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "Seed(\"@DATA@/bzt1394s_cap_r.bin\", 8); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_cap_r.bin\", "
        "                             FileMode.Open, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(16); b.Add(byte(0)); b.Add(byte(0)); "
        "try "
        "  var n := s.Read(b, 0, 3); "
        "  return 0; "
        "catch IndexOutOfRangeException => return 42; "
        "end; ")), 42);
}

BEZEL_TEST(stream_window_guard_1394_7_1, stream_receiver_write_window_is_checked_against_count_not_capacity) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var f := new FileStream(\"@DATA@/bzt1394s_cap_w.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "using var b := new Array<byte>(16); b.Add(byte(0)); b.Add(byte(0)); "
        "try "
        "  s.Write(b, 0, 3); "
        "  return 0; "
        "catch IndexOutOfRangeException => return 42; "
        "end; ")), 42);
}

// ===========================================================================
// E. A USER subclass of `Stream` (§1 Extensibility; §7.1 "Override points":
//    "The span overloads ... are fixed base implementations over the
//    windowed/async forms — not override points; a subclass that overrides the
//    windowed/async forms gets the correct behavior through them").
//    `Mem` overrides only the abstract members.
// ===========================================================================

// §7.1: `Write(ReadOnlySpan<byte>)` on the subclass delivers the span's whole
// window to the override: Mem now holds exactly [2,3,4].
BEZEL_TEST(stream_subclass_1394_7_1, user_subclass_span_write_delivers_the_window_to_the_override) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var d := new OwningBuffer<byte>(6); "
        "var k := 0; while k < 6 do d[k] := byte(k + 1); k += 1; end; "
        "using var m := new Mem(); "
        "m.Write(d.AsReadOnlySpan(1, 3)); "
        "if m.Length = 3L and m.Peek(0) = 2 and m.Peek(1) = 3 and m.Peek(2) = 4 "
        "   then return 1; end; "
        "return 0; ", kMem)), 1);
}

// §7.1: `Read(Span<byte>)` on the subclass returns the override's count (0 iff
// at end) and the override's bytes land in the span; the slots beyond keep
// their sentinel.
BEZEL_TEST(stream_subclass_1394_7_1, user_subclass_span_read_returns_the_overrides_count_and_bytes) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var a := new Array<byte>(3, byte(0)); "
        "a[0] := byte(1); a[1] := byte(2); a[2] := byte(3); "
        "using var m := new Mem(); "
        "m.Write(a, 0, 3); "
        "m.Position := 0L; "
        "using var d := new OwningBuffer<byte>(8); Fill(d, byte(9)); "
        "var n := m.Read(d.AsSpan()); "
        "var again := m.Read(d.AsSpan()); "
        "if n = 3 and again = 0 and d[0] = byte(1) and d[1] = byte(2) "
        "   and d[2] = byte(3) and d[3] = byte(9) then return 1; end; "
        "return 0; ", kMem)), 1);
}

// §7.1: the span overloads are declared on `Stream` and the windowed forms
// are virtual, so the same calls through a `Stream`-typed receiver bound to the
// subclass reach the override: span Write then span Read round-trips.
BEZEL_TEST(stream_subclass_1394_7_1, stream_typed_receiver_bound_to_a_user_subclass_round_trips_spans) {
    BEZEL_EXPECT_EQ(runChecked(prog(
        "using var src := new OwningBuffer<byte>(4); "
        "var k := 0; while k < 4 do src[k] := byte(20 + k); k += 1; end; "
        "using var m := new Mem(); "
        "var s: Stream := m; "
        "s.Write(src.AsReadOnlySpan()); "
        "m.Position := 0L; "
        "using var dst := new OwningBuffer<byte>(4); Fill(dst, byte(9)); "
        "var n := s.Read(dst.AsSpan()); "
        "if n = 4 and dst[0] = byte(20) and dst[3] = byte(23) and m.Length = 4L "
        "   then return 1; end; "
        "return 0; ", kMem)), 1);
}

// ===========================================================================
// F. The span-family type rules at the `Stream` surface (§7.1 declares
//    `Span<byte>` for Read and `ReadOnlySpan<byte>` for Write; §4.14: no
//    implicit record-to-record conversion, no widening of a read-only span).
//    Each must be REJECTED with a type-mismatch diagnostic that names the
//    parameter's span type, not the "no dispatch arm" backstop.
// ===========================================================================

// `Read` writes into its argument: a `ReadOnlySpan<byte>` is not a `Span<byte>`.
BEZEL_TEST(stream_span_reject_1394_7_1, stream_receiver_span_read_rejects_a_read_only_span) {
    BEZEL_EXPECT_TRUE(rejectedAsTypeMismatch(prog(
        "using var d := new OwningBuffer<byte>(4); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_rej1.bin\", "
        "                             FileMode.OpenOrCreate, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "return s.Read(d.AsReadOnlySpan()); "),
        "Span<byte>"));
}

// §4.14 (AsReadOnly): "passing a `Span<T>` where a `ReadOnlySpan<T>` is
// expected requires the explicit call": `s.Write(d.AsSpan())` is a type error.
BEZEL_TEST(stream_span_reject_1394_7_1, stream_receiver_span_write_rejects_a_writable_span_without_as_read_only) {
    BEZEL_EXPECT_TRUE(rejectedAsTypeMismatch(prog(
        "using var d := new OwningBuffer<byte>(4); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_rej2.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "var s: Stream := f; "
        "s.Write(d.AsSpan()); "
        "return 0; "),
        "ReadOnlySpan<byte>"));
}

// The same §4.14 rule on the `FileStream`-typed receiver (the declared
// signature is the one inherited from `Stream`, §7.2 "Stream operations").
BEZEL_TEST(stream_span_reject_1394_7_1, filestream_receiver_span_write_rejects_a_writable_span_without_as_read_only) {
    BEZEL_EXPECT_TRUE(rejectedAsTypeMismatch(prog(
        "using var d := new OwningBuffer<byte>(4); "
        "using var f := new FileStream(\"@DATA@/bzt1394s_rej3.bin\", "
        "                             FileMode.Create, FileAccess.ReadWrite); "
        "f.Write(d.AsSpan()); "
        "return 0; "),
        "ReadOnlySpan<byte>"));
}
