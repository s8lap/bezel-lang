// Regression rows for #9806 (stdlib §7.4, spec §14 virtual dispatch, v0.360):
// `Read()` / `ReadLine()` / `ReadToEnd()` through a `TextReader`-TYPED receiver
// holding an instance of a USER subclass dispatch to the subclass's override.
//
// §7.4 declares the three members abstract on `TextReader` and states "User
// code may derive from TextReader and TextWriter" (§1 Extensibility), so a
// `TextReader`-typed local holding `new Rd()` owns a virtual call. On r30-c1
// the built-in `TextReader` member arm (`TextReaderReceiverKind::TypedValue`)
// took the call, read STANDARD INPUT and ignored the receiver's vtable
// (`Read()` printed -1 per call at EOF; the loop total was -200, not 1400).
//
// The programs run with standard input closed (runAot's stdin), so a built-in
// read is observable as -1 / null / "".

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

// The issue's repro: 200 virtual `Read()` calls through a `TextReader` local.
BEZEL_TEST(textreader_user_dispatch_9806, read_through_typed_local_200x) {
    const std::string program =
        "module M;\n"
        "import System.IO;\n"
        "public class Rd: TextReader\n"
        "  public override method Read(): int\n"
        "    return 7;\n"
        "  end Read;\n"
        "  public override method ReadLine(): string?\n"
        "    return null;\n"
        "  end ReadLine;\n"
        "end Rd;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var total: int := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var r := new Rd();\n"
        "      var t: TextReader := r;\n"
        "      total += t.Read();\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1400\n"));
}

// `ReadLine()` and `ReadToEnd()` take the same virtual path, and two
// subclasses that declare the members in DIFFERENT orders (so their vtable
// slots differ) each reach their own override.
BEZEL_TEST(textreader_user_dispatch_9806, readline_readtoend_two_subclasses) {
    const std::string program =
        "module M;\n"
        "import System.IO;\n"
        "public class A: TextReader\n"
        "  public override method Read(): int\n"
        "    return 1;\n"
        "  end Read;\n"
        "  public override method ReadLine(): string?\n"
        "    return \"A-line\";\n"
        "  end ReadLine;\n"
        "  public override method ReadToEnd(): string\n"
        "    return \"A-all\";\n"
        "  end ReadToEnd;\n"
        "end A;\n"
        "public class B: TextReader\n"
        "  public override method ReadToEnd(): string\n"
        "    return \"B-all\";\n"
        "  end ReadToEnd;\n"
        "  public override method ReadLine(): string?\n"
        "    return \"B-line\";\n"
        "  end ReadLine;\n"
        "  public override method Read(): int\n"
        "    return 2;\n"
        "  end Read;\n"
        "end B;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var a: TextReader := new A();\n"
        "    var b: TextReader := new B();\n"
        "    var la := a.ReadLine();\n"
        "    if la <> null then Console.WriteLine(la); end;\n"
        "    var lb := b.ReadLine();\n"
        "    if lb <> null then Console.WriteLine(lb); end;\n"
        "    Console.WriteLine(a.ReadToEnd());\n"
        "    Console.WriteLine(b.ReadToEnd());\n"
        "    Console.WriteLine(a.Read() * 10 + b.Read());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("A-line\nB-line\nA-all\nB-all\n12\n"));
}
