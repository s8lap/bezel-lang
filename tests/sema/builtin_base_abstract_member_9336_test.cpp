// #9336 (stdlib §1 *Extensibility* / §7.4 / §7.1 / §3.2, spec §12 / §12.5,
// v0.361): a user subclass of a BUILT-IN class that stdlib §1 opens to user
// subclasses — `Encoding` (§3.2), `Stream` (§7.1), `TextReader` and
// `TextWriter` (§7.4) — that leaves one of that class's ABSTRACT members
// unimplemented was CONCRETE and instantiable.
//
// THE DEFECT. A built-in base resolves with NO user TypeSymbol
// (`declaration == nullptr`), so it never reaches `TypeSymbol::baseTypes`,
// which is the list the abstract-member completeness BFS in
// `Resolver::checkAbstractImplementations` walks. It lands on the deriving
// class's `nonSymbolBaseRefs` instead, and that list was read nowhere near
// the BFS — so the built-in surface contributed NO obligation and the check
// had nothing to report. Spec §12 says "`abstract` on a member declares it
// without a body; every concrete subclass must override it" (§12.5), and
// §12 refuses the INSTANTIATION of an abstract class; a subclass that
// leaves `TextReader.Read()` unimplemented is abstract in everything but
// name.
//
// The rows below are the REJECTION side of that rule (each is RED without
// the fix: on the base the program compiles). The ADMITTING side — a
// complete subclass of each built-in, and an `abstract` subclass, which §12.5
// excuses — is left to the conformance corpus (the lane's probe directory,
// `corpus-candidates/`), because those programs are green on the base too.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// A `Main` that does nothing, so a row's verdict is the DECLARATION's and not
// something the body happens to trip over.
const char* kMain = R"(
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)";

}  // namespace

// THE ISSUE'S REPRO (issue #9336), verbatim: a user `TextReader` subclass
// that implements `ReadLine()` and leaves §7.4's abstract `Read()` alone.
// It is CONCRETE, so §12.5 refuses the declaration — and `new Bad()` with it
// (§12).
BEZEL_TEST(builtin_base_abstract_member_9336,
           textreader_missing_read_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public class Bad : TextReader
  public override method ReadLine(): string?
    return "x";
  end ReadLine;
end Bad;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Bad` does not implement inherited abstract member "
           "`Read`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME RULE, the other three built-ins stdlib §1 opens.
//
// `TextWriter` (§7.4) declares `Write(string)`, `Write(char)` and `Flush()`
// abstract; the row leaves `Flush()` out.
BEZEL_TEST(builtin_base_abstract_member_9336,
           textwriter_missing_flush_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public class W : TextWriter
  public override method Write(value: string)
  end Write;
  public override method Write(value: char)
  end Write;
end W;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `W` does not implement inherited abstract member "
           "`Flush`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// `Stream` (§7.1) declares five abstract PROPERTIES (`CanRead`, `CanWrite`,
// `CanSeek`, `Length`, `Position`) beside its abstract methods. §12.5 draws
// no distinction between a method and a property for the obligation, so the
// property side is the same rejection.
BEZEL_TEST(builtin_base_abstract_member_9336,
           stream_missing_property_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public class S : Stream
  public override method Read(buffer: Array<byte>, offset: int, count: int): int
    return 0;
  end Read;
  public override method Write(buffer: Array<byte>, offset: int, count: int)
  end Write;
  public override method Flush()
  end Flush;
  public override method Seek(offset: long, origin: SeekOrigin): long
    return offset;
  end Seek;
end S;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `S` does not implement inherited abstract member "
           "`CanRead`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// `Encoding` (§3.2) declares `GetBytes`, `GetString`, `GetByteCount` and the
// `Name` property abstract.
BEZEL_TEST(builtin_base_abstract_member_9336,
           encoding_missing_getstring_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public class E : Encoding
  public override property Name: string => "E";
end E;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `E` does not implement inherited abstract member "
           "`GetString`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE OBLIGATION REACHES A GRANDCHILD. `A` is `abstract`, so §12.5 excuses
// it — but a CONCRETE subclass of it must implement the built-in's abstract
// member itself, and `B` does not.
BEZEL_TEST(builtin_base_abstract_member_9336,
           transitive_subclass_missing_read_rejected_spec_12_5) {
    auto r = runAot(std::string(R"(
module P;
public abstract class A : TextReader
  public override method ReadLine(): string?
    return null;
  end ReadLine;
end A;
public class B : A
end B;
)") + kMain);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `B` does not implement inherited abstract member "
           "`Read`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
