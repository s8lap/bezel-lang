// Regression rows for #9534 (stdlib §7.1 / §7.2, spec §6.6 / §17.6 / §23.3,
// v0.360): a write to the WRITABLE built-in `Stream.Position` lands in every
// spelling, and a receiver typed as the abstract `Stream` reads and writes the
// concrete stream's `Position`.
//
// stdlib §7.1 declares, on `Stream`,
//
//   public abstract readonly property Length: long;
//   public abstract property Position: long;      // NO `readonly`: writable
//
// and "Read/Write(buffer, offset, count), Flush, Seek, Length, Position, and
// the CanRead/CanWrite/CanSeek properties are `abstract` — every concrete
// stream supplies them". Spec §6.6 makes `x OP= e` the read-modify-write
// `x := x OP e` and §17.6 makes `x++` / `x--` that with `1`. A `FileStream`
// (§7.2) is a seekable stream, so after `Position := 5` and `+= 3` it is at 8.
//
// Each row is red on r30-c1 (1ac80f562): the compound and increment stores
// were DROPPED (the first behind the `internal:` #4045 warning, the second
// silently), and every `Stream`-typed `Position` / `Length` / `Can*` access
// was either dropped (#4045) or lowered to nothing, so its `Console.WriteLine`
// printed no line at all (#3079).

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "support/test_data_paths.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Three user `Stream` subclasses: `Mem` introduces the overrides, `Mem2`
// re-overrides `Position` (reached through `Mem`'s vtable slot), and `Other`
// is an independent root whose setter throws on a negative position.
const char* kStreams =
    "public class Mem: Stream "
    "  protected _pos: int := 0; "
    "  public override property CanRead: bool => true; "
    "  public override property CanWrite: bool => false; "
    "  public override property CanSeek: bool => true; "
    "  public override method Read(buffer: Array<byte>, offset: int, count: int): int "
    "    return 0; "
    "  end Read; "
    "  public override method Write(buffer: Array<byte>, offset: int, count: int) "
    "  end Write; "
    "  public override method Flush() "
    "  end Flush; "
    "  public override method Seek(offset: long, origin: SeekOrigin): long "
    "    _pos := int(offset); "
    "    return offset; "
    "  end Seek; "
    "  public override property Length: long => 42L; "
    "  public override property Position: long "
    "    get => long(_pos); "
    "    set => do _pos := int(value); end; "
    "  end; "
    "end Mem; "
    "public class Mem2: Mem "
    "  public override property Position: long "
    "    get => long(_pos) + 1000L; "
    "    set => do _pos := int(value) * 2; end; "
    "  end; "
    "end Mem2; "
    "public class Other: Stream "
    "  public p: long := 0L; "
    "  public override property CanRead: bool => false; "
    "  public override property CanWrite: bool => true; "
    "  public override property CanSeek: bool => false; "
    "  public override method Read(buffer: Array<byte>, offset: int, count: int): int "
    "    return 0; "
    "  end Read; "
    "  public override method Write(buffer: Array<byte>, offset: int, count: int) "
    "  end Write; "
    "  public override method Flush() "
    "  end Flush; "
    "  public override method Seek(offset: long, origin: SeekOrigin): long "
    "    return offset; "
    "  end Seek; "
    "  public override property Length: long => 7L; "
    "  public override property Position: long "
    "    get => p; "
    "    set => do "
    "      if value < 0L then throw new InvalidOperationException(\"neg\"); end; "
    "      p := value; "
    "    end; "
    "  end; "
    "end Other; ";

}  // namespace

// The issue's repro (a): the compound spelling on a `FileStream`, for every
// arithmetic compound operator. 5 +3 = 8, -2 = 6, *3 = 18.
BEZEL_TEST(stream_position_9534_7_1, filestream_compound_position_store_lands) {
    const std::string program =
        "module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    using var st := new FileStream(\"@DATA@/bzt9534_a.bin\", FileMode.Create); "
        "    st.Position := 5L; "
        "    st.Position += 3L; "
        "    Console.WriteLine(st.Position); "
        "    st.Position -= 2L; "
        "    Console.WriteLine(st.Position); "
        "    st.Position *= 3L; "
        "    Console.WriteLine(st.Position); "
        "    var k: int := 4; "
        "    st.Position += k; "
        "    Console.WriteLine(st.Position); "
        "    return 0; "
        "  end Main; "
        "end C; ";
    auto r = runAotChecked(bezel::test::spliceDataPaths(program, "bzt9534"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("8\n6\n18\n22\n"));
}

// §17.6: `st.Position++` / `--` on a `FileStream`. On the base both were
// dropped WITHOUT any diagnostic. 5 ++ = 6, ++ = 7, -- = 6.
BEZEL_TEST(stream_position_9534_7_1, filestream_position_increment_lands) {
    const std::string program =
        "module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    using var st := new FileStream(\"@DATA@/bzt9534_b.bin\", FileMode.Create); "
        "    st.Position := 5L; "
        "    st.Position++; "
        "    st.Position++; "
        "    Console.WriteLine(st.Position); "
        "    st.Position--; "
        "    Console.WriteLine(st.Position); "
        "    return 0; "
        "  end Main; "
        "end C; ";
    auto r = runAotChecked(bezel::test::spliceDataPaths(program, "bzt9534"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n6\n"));
}

// The issue's repro (b): a `Stream`-typed local and a `Stream` parameter
// bound to a `FileStream`. `:=` 5, `+=` 3 -> 8, the parameter's `+=` 10 ->
// 18, `++` -> 19; `Length` is 0 (nothing written) and a ReadWrite file can
// read, write and seek.
BEZEL_TEST(stream_position_9534_7_1, stream_typed_filestream_position_reads_and_writes) {
    const std::string program =
        "module M; import System.IO; "
        "class C "
        "  public static method Show(s: Stream) "
        "    Console.WriteLine(s.Position); "
        "  end Show; "
        "  public static method Bump(s: Stream) "
        "    s.Position += 10L; "
        "  end Bump; "
        "  public static method Main(): int "
        "    using var st: Stream := new FileStream(\"@DATA@/bzt9534_c.bin\", FileMode.Create); "
        "    st.Position := 5L; "
        "    Console.WriteLine(st.Position); "
        "    st.Position += 3L; "
        "    C.Show(st); "
        "    C.Bump(st); "
        "    C.Show(st); "
        "    st.Position++; "
        "    C.Show(st); "
        "    Console.WriteLine(st.Length); "
        "    Console.WriteLine(st.CanRead); "
        "    Console.WriteLine(st.CanWrite); "
        "    Console.WriteLine(st.CanSeek); "
        "    return 0; "
        "  end Main; "
        "end C; ";
    auto r = runAotChecked(bezel::test::spliceDataPaths(program, "bzt9534"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("5\n8\n18\n19\n0\nTrue\nTrue\nTrue\n"));
}

// A `Stream` parameter bound to each user subclass reaches THAT subclass's
// override (§12.1): the same five spellings on `Mem` and `Other` go
// 0 +3 ++ *2 -1 -- = 6, and on `Mem2`, whose getter adds 1000 and whose
// setter doubles, they end at an internal 118218, read back as 119218.
// 200 iterations under ASan: each object is a heap allocation.
BEZEL_TEST(stream_position_9534_7_1, stream_typed_user_subclass_dispatches_to_its_override) {
    const std::string program =
        std::string(
            "module M; import System.IO; "
            "class C "
            "  public static method Bump(s: Stream): long "
            "    s.Position += 3L; "
            "    s.Position++; "
            "    s.Position *= 2L; "
            "    s.Position -= 1L; "
            "    s.Position--; "
            "    var t := s.Length; "
            "    if s.CanRead then t += 100L; end; "
            "    if s.CanWrite then t += 200L; end; "
            "    if s.CanSeek then t += 400L; end; "
            "    return s.Position * 10000L + t; "
            "  end Bump; "
            "  public static method Main(): int "
            "    var last := \"\"; "
            "    var i := 0; "
            "    while i < 200 do "
            "      using var m := new Mem(); "
            "      using var m2 := new Mem2(); "
            "      using var o := new Other(); "
            "      last := C.Bump(m).ToString() + \" \" + C.Bump(m2).ToString() + "
            "              \" \" + C.Bump(o).ToString(); "
            "      i += 1; "
            "    end; "
            "    Console.WriteLine(last); "
            "    return 0; "
            "  end Main; "
            "end C; ") +
        kStreams;
    auto r = runAotChecked(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // Mem: 6*10000 + 42 + 100 + 400; Mem2: 119218*10000 + 542; Other: 6*10000
    // + 7 + 200.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("60542 1192180542 60207\n"));
}

// An override's setter that throws propagates through the `Stream`-typed
// store (§23.3: an accessor is a member body), and the position keeps its
// previous value.
BEZEL_TEST(stream_position_9534_7_1, stream_typed_store_propagates_the_setters_exception) {
    const std::string program =
        std::string(
            "module M; import System.IO; "
            "class C "
            "  public static method Main(): int "
            "    using var o := new Other(); "
            "    var s: Stream := o; "
            "    s.Position := 6L; "
            "    try "
            "      s.Position := -1L; "
            "    catch "
            "      var e: InvalidOperationException => Console.WriteLine(\"caught \" + e.Message), "
            "    end try; "
            "    Console.WriteLine(s.Position); "
            "    return 0; "
            "  end Main; "
            "end C; ") +
        kStreams;
    auto r = runAotChecked(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught neg\n6\n"));
}

// §6.6 / §6.1: the compound store's `long` arithmetic is overflow-checked,
// like any other `long` location's, and a raise leaves the position as it
// was. On the base the store was dropped, so nothing raised.
BEZEL_TEST(stream_position_9534_7_1, filestream_compound_position_overflow_raises) {
    const std::string program =
        "module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    using var st := new FileStream(\"@DATA@/bzt9534_d.bin\", FileMode.Create); "
        "    st.Position := 10L; "
        "    try "
        "      st.Position += 9223372036854775807L; "
        "    catch "
        "      OverflowException => Console.WriteLine(\"overflow\"), "
        "    end try; "
        "    Console.WriteLine(st.Position); "
        "    return 0; "
        "  end Main; "
        "end C; ";
    auto r = runAotChecked(bezel::test::spliceDataPaths(program, "bzt9534"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("overflow\n10\n"));
}

// A generic subclass reached through a `Stream` receiver: the access must
// reach `G<int>`'s override (prints 3) or be refused at compile time with the
// #9641 implementation-limit diagnostic, never compile to a dropped store and
// an empty line. On the base it compiled and printed nothing.
BEZEL_TEST(stream_position_9534_7_1, stream_typed_position_on_a_generic_subclass_is_never_dropped) {
    const std::string program =
        "module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    using var g := new G<int>(); "
        "    var s: Stream := g; "
        "    s.Position := 3L; "
        "    Console.WriteLine(s.Position); "
        "    return 0; "
        "  end Main; "
        "end C; "
        "public class G<T>: Stream "
        "  private _pos: long := 0L; "
        "  public override property CanRead: bool => true; "
        "  public override property CanWrite: bool => true; "
        "  public override property CanSeek: bool => true; "
        "  public override method Read(buffer: Array<byte>, offset: int, count: int): int => 0; "
        "  public override method Write(buffer: Array<byte>, offset: int, count: int) "
        "  end Write; "
        "  public override method Flush() "
        "  end Flush; "
        "  public override method Seek(offset: long, origin: SeekOrigin): long => offset; "
        "  public override property Length: long => 0L; "
        "  public override property Position: long "
        "    get => _pos; "
        "    set => do _pos := value; end; "
        "  end; "
        "end G; ";
    auto r = runAotChecked(program);
    if (r.ran) {
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
        return;
    }
    bool refused = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("`Stream.Position` on a `Stream`-typed receiver cannot "
                           "yet dispatch to the generic `Stream` subclass `G`") !=
                std::string::npos &&
            d.message.find("implementation limit (#9641)") != std::string::npos)
            refused = true;
    BEZEL_EXPECT_TRUE(refused);
}

// #9787 (stdlib §7.1, spec §7.4 / §6.6 / §17.6, v0.360): the same stores and
// reads through a NULLABLE `Stream?` receiver after `if s <> null`. `Stream?`
// is a nullable reference (a plain pointer); it used to lower as the `{i8, i32}`
// placeholder, which lost the object, so every store was dropped SILENTLY and
// every read printed 0. 5 -> 7 (+= 2) -> 8 (++); Mem's setter prints
// "set called" per store.
BEZEL_TEST(stream_position_9787_7_1, narrowed_nullable_stream_store_and_read_land) {
    const std::string program =
        std::string("module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    using var m := new Mem(); "
        "    var s: Stream? := m; "
        "    if s <> null then "
        "      s.Position := 5L; "
        "      Console.WriteLine(s.Position); "
        "      s.Position += 2L; "
        "      Console.WriteLine(m.Position); "
        "      s.Position++; "
        "      Console.WriteLine(m.Position); "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end C; ") + kStreams;
    auto r = runAotChecked(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n7\n8\n"));
}

// The same through a `FileStream` bound to a `Stream?`, and a heap object per
// iteration (200x, the ASan leg checks the object is released once each).
BEZEL_TEST(stream_position_9787_7_1, narrowed_nullable_stream_loop_200) {
    const std::string program =
        std::string("module M; import System.IO; "
        "class C "
        "  public static method Main(): int "
        "    var total: long := 0L; "
        "    for var i in 0..<200 do "
        "      using var m := new Mem(); "
        "      var s: Stream? := m; "
        "      if s <> null then "
        "        s.Position := 3L; "
        "        s.Position += 1L; "
        "        s.Position++; "
        "        total += m.Position; "
        "      end; "
        "    end; "
        "    Console.WriteLine(total); "
        "    using var st := new FileStream(\"@DATA@/bzt9787_a.bin\", FileMode.Create); "
        "    var f: Stream? := st; "
        "    if f <> null then "
        "      f.Position := 5L; "
        "      f.Position += 3L; "
        "      Console.WriteLine(st.Position); "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end C; ") + kStreams;
    auto r = runAotChecked(bezel::test::spliceDataPaths(program, "bzt9787"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1000\n8\n"));
}
