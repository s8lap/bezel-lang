// #10931 (§12.1, v0.376): "An `override` matches exactly one virtual member".
// A class whose base (or whose ancestor's base) is a BUILT-IN interface or a
// BUILT-IN class had its §12.1 refusal SWITCHED OFF, so an `override` of a
// name NO base declares compiled — and the declaration became an unrelated
// new member that the base's own member shadowed at run time.
//
// THE DEFECT. The refusal needs the NEGATIVE "no base declares a member of
// that name". A built-in base carries no `TypeSymbol`, so its member list is
// not readable off the symbol graph — and the compiler answered "the member
// list is unknown" where §12.1 asks "does the base declare a member of that
// name". The two are not the same question, and the difference is a silent
// acceptance: EVERY name was admitted under a built-in base.
//
// The standard library's OWN declarations answer the question, and the house
// already keeps them: `kBuiltinIfaceMembers` (sema/BuiltinIfaceMembers.hpp)
// for the built-in interfaces, and `builtinAbstractSurface` for the four
// built-in classes stdlib §1's Extensibility row opens to inheritance
// (`Encoding` §3.2, `Stream` §7.1, `TextReader` / `TextWriter` §7.4). A name
// one of them declares is admitted BY NAME; every other name is refused.
//
// The rows below are the REJECTION side (each is RED without the fix: on the
// base the program compiles and runs). The ADMITTING side — a class that
// DOES override the members a built-in base declares — is the boundary
// control at the end (the one check a corpus case cannot express:
// `assertNoLeak` over a 200x loop, with the ASan leg) plus the lane's probe
// directory (`corpus-candidates/`).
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

// The §12.1 refusal, named at the member and at the class that declares it.
void expectOverrideRefused(const JitResult& r, const std::string& member,
                            const std::string& cls) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "`override " + member +
            "` matches no virtual member: no base class declares a member "
            "named `" + member + "`, and `override` requires one (in class `" +
            cls + "`, §12.1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// THE ISSUE'S REPRO, verbatim (issue #10931). The base lists the built-in
// `IDisposable`; the derived class declares an `override` of a name NO base
// declares.
//
// On the base this program COMPILES (no diagnostic at all) and RUNS, printing
// "2" — the derived class's own `Bogus`, unrelated to anything the base
// declares.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_name_under_builtin_interface_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A: IDisposable
  public virtual method F(): int => 0;
end A;
public class B: A
  public override method Bogus(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine((new B().Bogus()).ToString());
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Bogus", "B");
}

// The `private` spelling of the same defect (#10838's shape): a `private
// override` whose base declares no member of that name overrides nothing
// either.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_name_private_override_under_builtin_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A: IDisposable
  public virtual method F(): int => 0;
end A;
public class B: A
  private override method Bogus(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Bogus", "B");
}

// A PROPERTY, not a method: §12.1's rule is about "a method, property, or
// indexer" alike.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_property_under_builtin_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A: IDisposable
  public virtual method F(): int => 0;
end A;
public class B: A
  public override property Bogus: int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Bogus", "B");
}

// A BUILT-IN CLASS base — stdlib §7.1's `Stream`. The base declares
// `Read` / `Write` / `Flush` / `Seek` / `CanRead` / `CanWrite` / `CanSeek` /
// `Length` / `Position` / `ReadAsync` / `WriteAsync`; `NoSuch` is none of
// them.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_name_under_builtin_class_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class Mem: Stream
  public override method NoSuch(): int => 0;
end Mem;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "NoSuch", "Mem");
}

// A MISSPELT name: the built-in `TextReader` (stdlib §7.4) declares `Read`
// and `ReadLine`; `Raed` is neither. One message, naming the member and the
// class that declares it.
BEZEL_TEST(override_builtin_base_no_member_10931,
           misspelt_name_under_builtin_class_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class Rdr: TextReader
  public override method Raed(): int => -1;
end Rdr;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Raed", "Rdr");
}

// TWO LEVELS UP: the built-in base is on the GRANDPARENT, and the middle
// class is a plain user class. The refusal must reach through it.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_name_two_levels_under_builtin_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class A: Stream
end A;
public abstract class B: A
end B;
public class C: B
  public override method Bogus(): int => 2;
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Bogus", "C");
}

// A GENERIC base: `G<T>: Stream` instantiated at `int`. The built-in base is
// on the generic class, and the member list of a built-in base does not
// depend on the type argument — but the refusal must reach the derived
// class all the same.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_name_under_generic_builtin_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class G<T>: Stream
end G;
public abstract class H: G<int>
  public override method Bogus(): int => 2;
end H;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Bogus", "H");
}

// An INDEXER: §23.4 makes an indexer anonymous, and no base declares one.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_indexer_under_builtin_base_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.IO;
public abstract class Mem: Stream
  public override property [i: int]: int => 0;
end Mem;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "indexer", "Mem");
}

// A built-in EXCEPTION class together with a built-in INTERFACE: the §31.4
// surface is checked on its own path, and the interface's member list is the
// standard library's own — neither of them declares `Bogus`.
BEZEL_TEST(override_builtin_base_no_member_10931,
           undeclared_name_under_exception_and_builtin_interface_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class E: Exception, IDisposable
  public constructor() base("e"); end constructor;
  public override method Bogus(): int => 2;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)");
    expectOverrideRefused(r, "Bogus", "E");
}

// THE ADMITTING SIDE — the boundary control. A user class that derives from
// the built-in `Stream` (stdlib §7.1) and DOES override the members the
// standard library declares for it — the abstract windowed `Read` / `Write`,
// `Flush`, `Seek`, the five abstract properties, the two `virtual` async
// members — plus `Object`'s three (§8.1), so it compiles, RUNS, dispatches
// through the override, and is leak-free over a 200x loop.
//
// This row is GREEN on the base and on the fix; it is the suite's one
// boundary control, and it is the check a corpus case cannot express
// (`assertNoLeak` over a loop, with the ASan leg). It is RED under a
// plausible wrong fix — one that refuses EVERY class that lists a built-in
// base, or one that takes the built-in member set to be the ABSTRACT members
// only (so `ReadAsync` / `WriteAsync`, which stdlib §7.1 declares `virtual`
// without `abstract`, would be refused), or one that drops `Object`'s three.
//
// 200 rounds x (1 + 7) = 1600; 1600 mod 251 = 94.
BEZEL_TEST(override_builtin_base_no_member_10931,
           builtin_class_valid_overrides_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module M;
import System;
import System.IO;
import System.Threading;
public class Mem: Stream
  private _name: string := "mem";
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
  public override method ToString(): string => _name;
  public override method Equals(other: Object?): bool => other is Mem;
  public override method GetHashCode(): int => 7;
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
