// Regression test for issue #10082 -- a NARROWED `DictionaryEntry<K, V>?`
// local used as the entry operand of `d.Contains(e)`, `e in d` or
// `d.Remove(e)` read the nullable `{i8 hasValue; {K, V}}` slot as the bare
// `{K, V}` struct: `Dictionary<int,int>` answered False for a present entry
// and a string-keyed dictionary crashed (ASan SEGV).
//
// THE SPEC. stdlib §4.8 (v0.355): "`Contains(entry)` is `true` iff the key is
// present and the stored value equals `entry.Value`; `Remove(entry)` removes
// only when both match". Spec §17.5 (v0.361): `x in c` is the call
// `c.Contains(x)`. §7.2: a nullable local narrowed by `<> null` is usable at
// the non-nullable type. `ElementAtOrNull` (stdlib §5) yields the `T?` entry.
//
// Every row asserts the program's EXACT stdout, 200 iterations each.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string program(const char* k, const char* v, const char* k0,
                    const char* v0, const char* use) {
    std::string p =
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var hits := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var d := new Dictionary<";
    p += k; p += ", "; p += v; p += ">();\n      d[";
    p += k0; p += "] := "; p += v0;
    p += ";\n"
        "      var e := d.ElementAtOrNull(0);\n"
        "      if e <> null then\n"
        "        if ";
    p += use;
    p += " then hits := hits + 1; end if;\n"
        "      end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(hits);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    return p;
}

void expect200(const std::string& src) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

}  // namespace

BEZEL_TEST(dictionary_entry_nullable_narrowed_10082, contains_int_int) {
    expect200(program("int", "int", "1", "10", "d.Contains(e)"));
}
BEZEL_TEST(dictionary_entry_nullable_narrowed_10082, in_int_int) {
    expect200(program("int", "int", "1", "10", "e in d"));
}
BEZEL_TEST(dictionary_entry_nullable_narrowed_10082, remove_int_int) {
    expect200(program("int", "int", "1", "10", "d.Remove(e)"));
}
BEZEL_TEST(dictionary_entry_nullable_narrowed_10082, contains_string_string) {
    expect200(program("string", "string", "\"a\"", "\"b\"", "d.Contains(e)"));
}
BEZEL_TEST(dictionary_entry_nullable_narrowed_10082, in_string_string) {
    expect200(program("string", "string", "\"a\"", "\"b\"", "e in d"));
}
BEZEL_TEST(dictionary_entry_nullable_narrowed_10082, remove_string_string) {
    expect200(program("string", "string", "\"a\"", "\"b\"", "d.Remove(e)"));
}
