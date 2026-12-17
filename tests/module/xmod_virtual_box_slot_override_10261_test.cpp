// Module -- #10261 (§28.9, §12.1, §8.6, §2.8.3, v0.361): a `virtual` slot whose implementations
// live in DIFFERENT modules. The exporting module's own reader of the slot released the importing
// module's override's result as a §8.6 box.
//
// THE RULE. §12.1 (v0.361): "To override a virtual member in a derived class, mark the matching
// member `override`. Visibility, return type, parameter types, and parameter modifiers must match
// the base member exactly" -- nothing confines the override to the base's module, so the code
// that reads the slot may have been compiled before the body that answers it was written. §8.6:
// a record used where an interface or `Object` is expected "is boxed ... Boxed values are
// runtime-managed (§28.9)"; §28.9: of the runtime-managed types "None of them is a class". The
// base body's result is a box the implementation reclaims; the override's is a class instance
// that it must not reclaim as a box.
//
// THE DEFECT. The library decided from ITS OWN body that the slot produces a box and released
// every result as one. A later module's class instance has no refcount: "bezel: fatal: refcount
// over-release (box)". #10219's guard asks the value what it is, but leaves a class the calling
// module cannot name to the unguarded operation -- because the library cannot name it anywhere
// else either: `bz_obj_is_string` answers from the same per-module table, so the library's
// `Console.WriteLine(o)`, `o.ToString()` and `o is string` took a later module's class instance
// for a string -- and its field disposal took an importer's boxed RECORD for one, and leaked it.
//
// THE FIX. Both questions are answered from the PROGRAM-WIDE vtable index (`VtableIndexPass` in
// src/codegen/LlvmBackend.cpp, `bz_program_vtables` in the runtime): a class instance of ANY
// module is not released as a box, and is not a string. The convention is derived from the
// exporter alone -- its own `virtual` box-producing method is what turns the guard on -- and
// nothing is inferred by, or required of, the importer.
//
// THE ORACLE. `runAotModulesChecked` (generated-code ASan + LeakSanitizer) on a real multi-module
// build; every program reads the slot 200 times (the print row: 3). Every row is RED on the
// commit's parent (the single-module fix of #10219) and GREEN with this commit.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotModulesChecked;

namespace {

void expectClean(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// The exporting module `L<sfx>`: the slot (declared `slot`), its base body (a boxed record), and
// the library's OWN readers of it -- `H.Set` stores the result in a field, `R.Run` runs `body`.
// `R.Kind` answers 2 for a string, 3 for the library's record and 5 for anything else.
std::string lib(const std::string& sfx, const std::string& slot, const std::string& body) {
    return "module L" + sfx + R"BZL(;
public interface IUser
  method Id(): int;
end IUser;
public record RUser: IUser
  public method Id(): int => 3;
end RUser;
public class Base
  public v: RUser;
  public constructor()
    v := new RUser();
  end constructor;
  public virtual method Get(): )BZL" + slot + R"BZL( => this.v;
end Base;
public class H
  public f: )BZL" + slot + R"BZL(?;
  public constructor()
  end constructor;
  public method Set(b: Base)
    f := b.Get();
  end Set;
end H;
public class R
  public static method Kind(x: Object?): int
    if x = null then
      return 0;
    end if;
    if x is string then
      return 2;
    end if;
    if x is RUser then
      return 3;
    end if;
    return 5;
  end Kind;
  public static method Run(b: Base): int
)BZL" + body + R"BZL(
  end Run;
end R;
)BZL";
}

// The importing module `A<sfx>`: the override returns `ret`, and `Main` calls the library's
// reader `n` times on a `Base`-typed reference to a `Derived` whose base class is `baseClass`.
std::string app(const std::string& sfx, const std::string& slot, const std::string& ret, int n,
                const std::string& extraImport = "", const std::string& baseClass = "") {
    const std::string L = "L" + sfx;
    return "module A" + sfx + ";\nimport " + L + ";\n" + extraImport + R"BZL(
public class CUser: )BZL" + L + R"BZL(.IUser
  public method Id(): int => 7;
end CUser;
record BUser: )BZL" + L + R"BZL(.IUser
  public method Id(): int => 9;
end BUser;
class Derived: )BZL" + (baseClass.empty() ? L + ".Base" : baseClass) + R"BZL(
  public owned c: CUser;
  public rb: BUser;
  public owned o: Object;
  public constructor()
    base();
    c := new CUser();
    rb := new BUser();
    o := new Object();
  end constructor;
  public override method Get(): )BZL" + (slot == "IUser" ? L + ".IUser" : slot) + " => " + ret + R"BZL(;
end Derived;
class P
  public static method Main(): int
    var b: )BZL" + L + R"BZL(.Base := new Derived();
    var i := 0;
    var s := 0;
    while i < )BZL" + std::to_string(n) + R"BZL( do
      s := s + )BZL" + L + R"BZL(.R.Run(b);
      i := i + 1;
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end P;
)BZL";
}

// The library's readers of an interface-typed slot: a local, its reassignment, and a field stored
// twice.
const char* kInterfaceReads = R"BZL(
    var u := b.Get();
    var n := u.Id();
    u := b.Get();
    n := n + u.Id();
    var h := new H();
    h.Set(b);
    h.Set(b);
    return n + h.f!.Id();)BZL";

// The same for an `Object`-typed slot, asking each value what it is.
const char* kObjectReads = R"BZL(
    var u := b.Get();
    var n := R.Kind(u);
    u := b.Get();
    n := n + R.Kind(u);
    var h := new H();
    h.Set(b);
    h.Set(b);
    return n + R.Kind(h.f);)BZL";

}  // namespace

// The issue's own repro (#10261): the library's `Read()` binds `this.Get()` to a local; the
// importer's override returns a class the library has never seen. 200 * 7 = 1400.
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           issue_repro_exporters_reader_of_an_importers_class_override_does_not_release_it_as_a_box_spec_28_9_v0_361) {
    expectClean(runAotModulesChecked(
                    {{"L10261i", R"BZL(
module L10261i;
public interface IUser
  method Id(): int;
end IUser;
public record RUser: IUser
  public method Id(): int => 3;
end RUser;
public class Base
  public v: RUser;
  public constructor()
    v := new RUser();
  end constructor;
  public virtual method Get(): IUser => this.v;
  public method Read(): int
    var u := this.Get();      // the library's OWN reader of the virtual slot
    return u.Id();
  end Read;
end Base;
)BZL"},
                     {"A10261i", R"BZL(
module A10261i;
import L10261i;
public class CUser: L10261i.IUser
  public method Id(): int => 7;
end CUser;
class Derived: L10261i.Base
  public owned c: CUser;
  public constructor()
    base();
    c := new CUser();
  end constructor;
  public override method Get(): L10261i.IUser => this.c;
end Derived;
class P
  public static method Main(): int
    var b: L10261i.Base := new Derived();
    var i := 0;
    var s := 0;
    while i < 200 do
      s := s + b.Read();
      i := i + 1;
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end P;
)BZL"}},
                    "A10261i"),
                "1400\n");
}

// The library reads the slot into a local, reassigns it, and stores it twice into a field of a
// holder of its own -- the reader positions the two earlier attempts at #10219 got wrong.
// 200 * (7 + 7 + 7) = 4200.
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           exporters_reassigned_local_and_field_of_an_importers_class_override_spec_28_9_v0_361) {
    expectClean(runAotModulesChecked({{"L10261r", lib("10261r", "IUser", kInterfaceReads)},
                                      {"A10261r", app("10261r", "IUser", "this.c", 200)}},
                                     "A10261r"),
                "4200\n");
}

// The slot is `Object`-typed, and the library asks each value what it is. The importer's class is
// neither the library's record nor a string: 200 * (5 + 5 + 5) = 3000. (Taking the instance for a
// string answers 2 each time.)
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           exporters_object_typed_slot_reader_of_an_importers_class_override_spec_8_6_v0_361) {
    expectClean(runAotModulesChecked({{"L10261o", lib("10261o", "Object", kObjectReads)},
                                      {"A10261o", app("10261o", "Object", "this.c", 200)}},
                                     "A10261o"),
                "3000\n");
}

// The override returns an instance of the `Object` ROOT class the importer allocated. The root is
// the one class whose vtable carries the same no-op disposer every box vtable does, and each
// module has a root vtable of its own. 200 * (5 + 5 + 5) = 3000.
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           exporters_object_typed_slot_reader_of_an_importers_object_root_instance_spec_28_9_v0_361) {
    expectClean(runAotModulesChecked({{"L10261t", lib("10261t", "Object", kObjectReads)},
                                      {"A10261t", app("10261t", "Object", "this.o", 200)}},
                                     "A10261t"),
                "3000\n");
}

// Three modules: the slot's base and reader, a derived class that does not override it, and the
// override -- a class of the THIRD module. 200 * (7 + 7 + 7) = 4200.
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           three_modules_exporters_reader_of_a_class_override_two_modules_downstream_spec_12_1_v0_361) {
    expectClean(runAotModulesChecked(
                    {{"L10261m", lib("10261m", "IUser", kInterfaceReads)},
                     {"M10261m", R"BZL(
module M10261m;
import L10261m;
public class Mid: L10261m.Base
  public constructor()
    base();
  end constructor;
end Mid;
)BZL"},
                     {"A10261m",
                      app("10261m", "IUser", "this.c", 200, "import M10261m;\n", "M10261m.Mid")}},
                    "A10261m"),
                "4200\n");
}

// The library PRINTS the slot's result (`Console.WriteLine(Object)`, the result never bound). The
// importer's class has no `ToString` of its own, so §2.8.3's default prints its qualified name --
// three lines of it, then the count. (Taken for a string, the instance prints as whatever its
// first three words spell.)
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           exporter_printing_an_importers_class_override_result_prints_the_class_name_spec_2_8_3_v0_361) {
    expectClean(runAotModulesChecked(
                    {{"L10261p", lib("10261p", "Object", R"BZL(
    Console.WriteLine(b.Get());
    return 1;)BZL")},
                     {"A10261p", app("10261p", "Object", "this.c", 3)}},
                    "A10261p"),
                "A10261p.CUser\nA10261p.CUser\nA10261p.CUser\n3\n");
}

// The library calls `ToString()` on the slot's result: the default name of the importer's class,
// "A10261s.CUser", 13 characters. 200 * 13 = 2600.
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           exporter_calling_tostring_on_an_importers_class_override_result_spec_2_8_3_v0_361) {
    expectClean(runAotModulesChecked(
                    {{"L10261s", lib("10261s", "Object", R"BZL(
    var u := b.Get();
    return u.ToString().Length;)BZL")},
                     {"A10261s", app("10261s", "Object", "this.c", 200)}},
                    "A10261s"),
                "2600\n");
}

// The override returns the IMPORTER's record, boxed: a box whose vtable the library cannot name.
// The library's holder releases its field through the walker that first asks whether the value is
// a string, and the per-module table answered "a string" for this box: it was never released
// (LeakSanitizer: 9600 bytes in 400 allocations, both stores of each iteration). It is also the
// boundary of the guard: a box of another module must still be released, so a fix that answers
// "a vtable this module does not list is not a box" stays red here. 200 * (9 + 9 + 9) = 5400.
BEZEL_TEST(module_xmod_virtual_box_slot_override_10261,
           exporters_holder_of_an_importers_record_override_releases_every_box_spec_28_9_v0_361) {
    expectClean(runAotModulesChecked({{"L10261c", lib("10261c", "IUser", kInterfaceReads)},
                                      {"A10261c", app("10261c", "IUser", "this.rb", 200)}},
                                     "A10261c"),
                "5400\n");
}
