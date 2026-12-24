// #11327 (§12.1, v0.376): "Visibility, return type, parameter types, and
// parameter modifiers must match the base member exactly".
//
// THE DEFECT. An `override` of a BUILT-IN base's member was checked by NAME
// alone: the standard library's own member list (`kBuiltinIfaceMembers` for
// the built-in interfaces, `builtinAbstractSurface` for the four built-in
// classes stdlib §1's Extensibility row opens to inheritance) says only THAT
// a base declares a member of that name — never WHAT it declares. So an
// `override` whose signature does not match the base member's at all was
// ACCEPTED, and the declaration became a member that shadows the base's own
// without ever being its override.
//
// The issue's own repro — `public override property CanRead: string` over
// `Stream`'s `CanRead: bool` (stdlib §7.1) — compiled and printed "x".
// The same shape against a USER base is refused with §12.1's own wording
// ("override of `CanRead` does not match the base member's property type").
//
// THE FIX. The built-in bases' DECLARED SIGNATURES are read from the house's
// ONE statement of them (the built-in interface table's mini-notation, and the
// built-in class table's own rows), and an `override` is checked against them
// exactly as an `override` of a user base's member is checked against that
// member — the house's own §11.2 type comparison, and §12.1's one parameter
// widening (`T` -> `T?`).
//
// The rows below are the REJECTION side (each is RED without the fix: on the
// base the program compiles and runs). The ADMITTING side — a class that
// DOES override the members a built-in base declares, at their declared
// signatures — is the boundary control at the end (the one check a corpus
// case cannot express: `assertNoLeak` over a 200x loop, with the ASan leg)
// plus the lane's probe directory (`corpus-candidates/`).
#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The §12.1 signature refusal, named at the member and at the axis.
void expectSignatureRefused(const JitResult& r, const std::string& member,
                             const std::string& what) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "override of `" + member + "` does not match the base member's " +
            what + " (§12.1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// THE ISSUE'S REPRO, verbatim (issue #11327). The base lists the built-in
// `Stream`; the derived class declares an `override` of its `CanRead`
// property with ANOTHER type.
//
// On the base this program COMPILES (no diagnostic at all) and RUNS, printing
// "x" — the derived class's own `CanRead`, unrelated to the base's slot.
BEZEL_TEST(override_builtin_base_signature_11327,
           stream_property_override_with_another_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class S1: Stream
  public override property CanRead: string => "yes";
end S1;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "CanRead", "property type");
}

// The same axis on a METHOD's return type: stdlib §7.1 declares
// `Read(buffer: Array<byte>, offset: int, count: int): int`.
BEZEL_TEST(override_builtin_base_signature_11327,
           stream_method_override_with_another_return_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class S1: Stream
  public override method Read(buffer: Array<byte>, offset: int, count: int): string => "";
end S1;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Read", "return type");
}

// The parameter axis: stdlib §7.1 declares `Read`'s first parameter as
// `Array<byte>`.
BEZEL_TEST(override_builtin_base_signature_11327,
           stream_method_override_with_another_parameter_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class S1: Stream
  public override method Read(buffer: Array<int>, offset: int, count: int): int => 0;
end S1;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Read", "parameter types");
}

// The built-in base reached THROUGH a user base class in between: the
// signature is still the standard library's own.
BEZEL_TEST(override_builtin_base_signature_11327,
           builtin_base_under_user_base_signature_checked_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class Mid: Stream
  public override property CanRead: bool => true;
end Mid;
public abstract class S1: Mid
  public override property Length: string => "x";
end S1;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Length", "property type");
}

// stdlib §7.4: `TextReader.ReadLine()` returns `string?`.
BEZEL_TEST(override_builtin_base_signature_11327,
           textreader_method_override_with_another_return_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class R: TextReader
  public override method ReadLine(): int => 0;
end R;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "ReadLine", "return type");
}

// stdlib §7.4: `TextWriter.Write` declares `Write(value: string)` and
// `Write(value: char)` — no other parameter type.
BEZEL_TEST(override_builtin_base_signature_11327,
           textwriter_method_override_with_another_parameter_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class W: TextWriter
  public override method Write(value: int) end Write;
end W;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Write", "parameter types");
}

// stdlib §3.2: `Encoding.Name` is `string`.
BEZEL_TEST(override_builtin_base_signature_11327,
           encoding_property_override_with_another_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.Text;
public abstract class E: Encoding
  public override property Name: int => 0;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Name", "property type");
}

// A built-in INTERFACE head: stdlib §4.1 declares
// `IReadOnlyCollection<T>.Count: int`. The class is ABSTRACT, so §12.5's
// completeness obligation is excused there — and the §12.1 signature rule is
// what decides the declaration.
BEZEL_TEST(override_builtin_base_signature_11327,
           builtin_interface_property_override_with_another_type_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections.Generic;
public abstract class C: IReadOnlyCollection<int>
  public override property Count: string => "x";
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Count", "property type");
}

// stdlib §7.1: the SPAN overloads are "fixed base implementations over the
// windowed/async forms — not override points", so an `override` of them
// matches no virtual member.
BEZEL_TEST(override_builtin_base_signature_11327,
           fixed_base_implementation_override_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class S1: Stream
  public override method Read(buffer: Span<byte>): int => 0;
end S1;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)");
    expectSignatureRefused(r, "Read", "parameter count");
}

// THE ADMITTING SIDE — the boundary control. A user class that derives from
// the built-in `Stream` (stdlib §7.1) and DOES override the members the
// standard library declares for it — the abstract windowed `Read` / `Write`,
// `Flush`, `Seek`, the five abstract properties, and the two `virtual` async
// members — at their DECLARED signatures, so it compiles, RUNS, dispatches
// through the override, and is leak-free over a 200x loop.
//
// This row is GREEN on the base and on the fix; it is the suite's one
// boundary control, and it is the check a corpus case cannot express
// (`assertNoLeak` over a loop, with the ASan leg). It is RED under a
// plausible wrong fix — one that refuses EVERY `override` under a built-in
// base, or one that takes the built-in member set to be the ABSTRACT members
// only (so `ReadAsync` / `WriteAsync`, which stdlib §7.1 declares `virtual`
// without `abstract`, would be refused), or one that drops `Object`'s three.
//
// 200 rounds x (1 + 7) = 1600; 1600 mod 251 = 94.
BEZEL_TEST(override_builtin_base_signature_11327,
           builtin_class_valid_overrides_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module M;
import System;
import System.IO;
import System.Threading;
public class Mem: Stream
  public override property CanRead: bool => true;
  public override property CanWrite: bool => false;
  public override property CanSeek: bool => true;
  public override method Read(buffer: Array<byte>, offset: int, count: int): int
    buffer[offset] := 7;
    return 1;
  end Read;
  public override method Write(buffer: Array<byte>, offset: int, count: int)
  end Write;
  public override method Flush()
  end Flush;
  public override method Seek(offset: long, origin: SeekOrigin): long => offset;
  public override property Length: long => 42L;
  public override property Position: long => 0L;
  public async override method ReadAsync(buffer: Array<byte>, offset: int, count: int, token: CancellationToken): Task<int>
    buffer[offset] := 9;
    return 1;
  end ReadAsync;
  public async override method WriteAsync(buffer: Array<byte>, offset: int, count: int, token: CancellationToken): Task
  end WriteAsync;
end Mem;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var m: Mem := new Mem();
      var s: Stream := m;
      var buf := new Array<byte>(1, 0);
      total := total + s.Read(buf, 0, 1) + int(buf[0]);
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 94);
    BEZEL_EXPECT_EQ(r.stdoutText, "1600\n");
    assertNoLeak(r);
}
