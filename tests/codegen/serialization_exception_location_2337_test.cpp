// Regression tests for issue #2337 — `SerializationException`'s declared
// fault-location surface.
//
// stdlib §2.15 Errors (v0.360), verbatim: "`SerializationException` locates
// the fault through its declared surface — `Offset` for the binary format,
// `Line`/`Column` for JSON; the other format's properties are `null` on each
// instance, and all three are `null` on an instance raised by the write side".
// Declared there as `Offset: long?`, `Line: int?`, `Column: int?`.
//
// The facade rows in json_binary_facade_spec_2_15_test.cpp pin the RUNTIME's
// positioned raises (a JSON type mismatch, a binary truncation, the JSON
// exhaustion fault, a NaN write). These rows pin what those do not reach:
//
//   * a read fault the COMPILER raises (the synthesized Deserialize's
//     missing-required-field check) is located too — a JSON instance carries
//     Line/Column, not three nulls;
//   * the surface through a USER SUBCLASS of SerializationException — its
//     `.`, `this.` and bare spellings read the inherited header slots (null
//     for a user-constructed instance), and the subclass's own field after the
//     grown header keeps its value (the uniform block grew 48 -> 64 bytes and
//     the subclass mirrors it).
//
// Each row is RED on r30-c1: sema refused all three members there ("declared
// (stdlib §2.15) but is not yet implemented by this compiler (tracked
// #2337)").

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

// stdlib §2.15 Errors: a JSON read fault — here the synthesized Deserialize's
// own missing-required-field raise (§9.8), not a runtime-positioned one — is
// located by Line/Column, and its Offset (the binary format's) is null. The
// document is four lines long, so the fault is on a line > 1.
BEZEL_TEST(codegen_serialization_exception_location_2337,
           json_missing_field_fault_is_located_by_line_column_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<Person>("{\n  \"Name\": \"a\",\n  \"Age\": 1\n}");
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => do
        Console.WriteLine(e.Offset = null);
        Console.WriteLine(e.Line <> null);
        Console.WriteLine(e.Column <> null);
        Console.WriteLine((e.Line ?? 0) > 1);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\nTrue\n"));
}

// stdlib §2.15 Errors + spec §12.1: a class deriving from
// SerializationException inherits its declared surface. A user-constructed
// instance was raised by no reader, so all three are null through every
// spelling; the subclass's own field (stored after the inherited header)
// keeps its value.
BEZEL_TEST(codegen_serialization_exception_location_2337,
           user_subclass_inherits_location_surface_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class MyFault: SerializationException
  private _code: int;
  public constructor(message: string, code: int) base(message);
    _code := code;
  end constructor;
  public method Code(): int
    return _code;
  end Code;
  public method AllNull(): bool
    return Offset = null and this.Line = null and Column = null;
  end AllNull;
end MyFault;

public class Program
  public static method Main()
    try
      throw new MyFault("custom", 4242);
    catch
      var e: MyFault => do
        Console.WriteLine(e.Offset = null);
        Console.WriteLine(e.Line = null);
        Console.WriteLine(e.Column = null);
        Console.WriteLine(e.AllNull());
        Console.WriteLine(e.Code());
        Console.WriteLine(e.Message);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("True\nTrue\nTrue\nTrue\n4242\ncustom\n"));
}

// stdlib §2.15 Errors + spec §7.5: the null-conditional spelling reads the
// same surface — `e?.Offset` equals `e.Offset` on a binary fault (both
// non-null), and the JSON-only `Line`/`Column` are null through `?.` too.
BEZEL_TEST(codegen_serialization_exception_location_2337,
           null_conditional_reads_binary_location_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Person("Zoe", 30, true));
    using var cut := new OwningBuffer<byte>(blob.Length - 1);
    for var i in 0..<cut.Length do
      cut[i] := blob[i];
    end;
    try
      var q := Binary.Parse<Person>(cut.AsReadOnlySpan());
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => do
        var o1: long? := e.Offset;
        var o2: long? := e?.Offset;
        var l: int? := e?.Line;
        var c: int? := e?.Column;
        Console.WriteLine(o2 <> null);
        Console.WriteLine((o1 ?? -1) = (o2 ?? -2));
        Console.WriteLine(l = null);
        Console.WriteLine(c = null);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\nTrue\n"));
}

// stdlib §2.15 Errors + spec §9.8: a fault in the choice `$case`
// discriminator read (here the key is not `$case`) is a JSON read fault like
// any other — located by Line/Column (the bad key is on line 2), Offset null.
BEZEL_TEST(codegen_serialization_exception_location_2337,
           json_choice_discriminator_fault_is_located_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

choice P: ISerializable, IDeserializable
  Note(text: string, n: int), Ping;
end P;

public class Program
  public static method Main()
    try
      var q := Json.Parse<P>("{\n  \"kind\": \"Ping\"\n}");
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => do
        Console.WriteLine(e.Offset = null);
        Console.WriteLine(e.Line ?? 0);
        Console.WriteLine(e.Column <> null);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n2\nTrue\n"));
}
