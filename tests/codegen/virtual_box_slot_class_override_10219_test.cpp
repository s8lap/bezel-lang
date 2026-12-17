// #10219 (§28.9, §12.1, §8.6, v0.361): a `virtual` slot whose base body returns a record BOXED at
// its interface / `Object` return type, and whose `override` returns a CLASS reference.
//
// THE RULE. §12.1 (v0.361): "To override a virtual member in a derived class, mark the matching
// member `override`. Visibility, return type, parameter types, and parameter modifiers must match
// the base member exactly" -- one slot, one signature, any number of bodies, and the caller cannot
// know which body ran. §8.6: "When a value type is used where `Object` (or an interface
// implemented by the value type) is expected, the value is boxed: a heap-allocated wrapper holds
// the value. ... Boxed values are runtime-managed (§28.9)." §28.9 lists the runtime-managed types
// -- "None of them is a class" -- and says of each that "the type's lifetime is managed by the
// runtime without user involvement"; of a box, that "a boxed value is an immutable shared
// reference". So the base body's result is a box the implementation must reclaim, the override's
// result is a class instance the implementation must NOT reclaim as one, and both come out of
// the same call.
//
// THE DEFECT. The reader of the slot decided how to discharge the result from the STATICALLY
// resolved body: `Base.Get` boxes, so the reader released the result as a box. When dispatch
// reached `Derived.Get` the result was a class instance, which has no refcount: the release
// decremented its disposed-flag word -- "bezel: fatal: refcount over-release (box)".
//
// THE FIX. The value is the only thing that knows what it is, so the box operation asks it. In a
// module that has a dispatched (`virtual` / `override`) box-producing method, every box retain
// and release tests its operand (`Emitter::installGuardedBoxOps`, `bz_box_release_guarded`) and
// is not run on one PROVEN not to be a box: a class instance, the `Object` root, a string. No
// reader carries a "this local holds a box" bit of its own, so no path can leave one stale --
// which is what the two earlier attempts at this issue got wrong (a reassigned local, then a
// field that is also passed by `ref`). An operand that is no live object at all is not skipped:
// it is reported as §28.9's over-release.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LeakSanitizer): a row passes iff the program
// runs to exit code 0 with no sanitizer finding and prints the hand-derived total. Every shape
// runs 200 times, so one lost box per iteration is a leak report and one release too many aborts.
//
// Every row but the two named controls is RED on the commit's parent (r30-c1) -- the
// over-release abort, or for the string rows a crash / a leak -- and GREEN with the fix.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory error fired; a marker
// otherwise (a sanitizer abort produces no usable stdout).
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

// The issue's types. `slot` is the slot's declared return type (`IUser` or `Object`); the override
// returns `ret`, a field of `Derived` declared by `field` and initialised by `init`.
std::string typesWith(const std::string& slot, const std::string& field,
                      const std::string& init, const std::string& ret) {
    return R"BZL(
module M;
public interface IUser
  method Id(): int;
end IUser;
public record RUser: IUser
  public method Id(): int => 3;
end RUser;
class CUser: IUser
  public method Id(): int => 7;
end CUser;
class Base
  public v: RUser;
  public constructor()
    v := new RUser();
  end constructor;
  public virtual method Get(): )BZL" + slot + R"BZL(
    return this.v;
  end Get;
end Base;
class Derived: Base
  )BZL" + field + R"BZL(
  public constructor()
    base();
    )BZL" + init + R"BZL(
  end constructor;
  public override method Get(): )BZL" + slot + R"BZL(
    return )BZL" + ret + R"BZL(;
  end Get;
end Derived;
)BZL";
}

// The issue's own override: an owned CLASS field.
std::string types(const std::string& slot) {
    return typesWith(slot, "public owned c: CUser;", "c := new CUser();", "this.c");
}

// Readers of an `Object`-typed slot: a local, its reassignment, and an `Object?` field stored
// twice. `K.Of` answers 7 for the class, 3 for the record and 5 for anything else.
const char* kObjectReaders = R"BZL(
class K
  public static method Of(x: Object?): int
    if x is CUser then
      return 7;
    end if;
    if x is RUser then
      return 3;
    end if;
    return 5;
  end Of;
end K;
class Holder
  private _f: Object?;
  public constructor()
  end constructor;
  public method Set(b: Base)
    _f := b.Get();
  end Set;
  public method Kind(): int => K.Of(_f);
end Holder;
)BZL";

const char* kObjectReads = R"BZL(
      var u := b.Get();
      s := s + K.Of(u);
      u := b.Get();
      s := s + K.Of(u);
      var h := new Holder();
      h.Set(b);
      h.Set(b);
      s := s + h.Kind();
)BZL";

// `Main`: `b` is a `Base`-typed reference to a `dyn` instance; `body` runs `n` times.
std::string mainOf(const std::string& dyn, int n, const std::string& body) {
    return R"BZL(
class P
  public static method Main(): int
    var b: Base := new )BZL" + dyn + R"BZL(();
    var s := 0;
    var i := 0;
    while i < )BZL" + std::to_string(n) + R"BZL( do
      i := i + 1;
)BZL" + body + R"BZL(
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end P;
)BZL";
}

// A holder whose private field receives the slot's result and is ALSO passed by `ref` (on a path
// that never runs): the shape the second attempt at this issue leaked on.
const char* kHolder = R"BZL(
class Holder
  private _f: IUser?;
  public constructor()
  end constructor;
  public method Set(b: Base)
    _f := b.Get();
  end Set;
  public method Id(): int
    if _f = null then
      return 0;
    end if;
    return _f!.Id();
  end Id;
  public method Poke(n: int): int
    if n < 0 then
      return Holder.Touch(ref _f);
    end if;
    return 0;
  end Poke;
  public static method Touch(ref x: IUser?): int
    return 0;
  end Touch;
end Holder;
)BZL";

const char* kReassignedLocal = R"BZL(
      var u := b.Get();
      s := s + u.Id();
      u := b.Get();
      s := s + u.Id();
)BZL";

const char* kFieldAlsoPassedByRef = R"BZL(
      var h := new Holder();
      h.Set(b);
      h.Set(b);
      s := s + h.Id() + h.Poke(1);
)BZL";

}  // namespace

// The issue's own repro (#10219), verbatim: `var u := b.Get();` through a `Base`-typed receiver
// whose dynamic type is `Derived`. 200 * 7 = 1400, then the receiver spelling prints 7.
static const char* k_issue_repro = R"BZL(
module M;
public interface IUser
  method Id(): int;
end IUser;
public record RUser: IUser
  public method Id(): int => 3;
end RUser;
class CUser: IUser
  public method Id(): int => 7;
end CUser;
class Base
  public v: RUser;
  public constructor()
    v := new RUser();
  end constructor;
  public virtual method Get(): IUser
    return this.v;
  end Get;
end Base;
class Derived: Base
  public owned c: CUser;
  public constructor()
    base();
    c := new CUser();
  end constructor;
  public override method Get(): IUser
    return this.c;
  end Get;
end Derived;
class P
  public static method Main(): int
    var b: Base := new Derived();
    var s := 0;
    var i := 0;
    while i < 200 do
      var u := b.Get();
      s := s + u.Id();
      i := i + 1;
    end while;
    Console.WriteLine(s);
    Console.WriteLine(b.Get().Id());
    return 0;
  end Main;
end P;
)BZL";

BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           issue_repro_local_bound_to_a_class_override_of_a_boxing_virtual_is_not_released_as_a_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_issue_repro), std::string("1400\n7\n"));
}

// The local is REASSIGNED from the slot: the displaced class reference and the last one are both
// left alone. 200 * (7 + 7) = 2800.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           reassigned_local_holding_a_class_override_result_is_not_released_as_a_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(types("IUser") + mainOf("Derived", 200, kReassignedLocal)),
                    std::string("2800\n"));
}

// A private FIELD receives the slot's result twice and is also passed by `ref`: neither the
// displaced class reference nor the one the holder still has is released as a box. 200 * 7 = 1400.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           field_also_passed_by_ref_holding_a_class_override_result_is_not_released_as_a_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(types("IUser") + kHolder + mainOf("Derived", 200, kFieldAlsoPassedByRef)),
        std::string("1400\n"));
}

// The slot is `Object`-typed (§8.6: a record converted to `Object` is boxed too): a local, its
// reassignment and an `Object?` field stored twice. 200 * (7 + 7 + 7) = 4200.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           object_typed_slot_local_reassignment_and_field_of_a_class_override_result_spec_8_6_v0_361) {
    BEZEL_EXPECT_EQ(runOut(types("Object") + kObjectReaders + mainOf("Derived", 200, kObjectReads)),
                    std::string("4200\n"));
}

// The override returns an instance of the `Object` ROOT class through the `Object` slot. The root
// is the one class whose vtable carries the same no-op disposer every box vtable does, so "its
// disposer is the boxes' one" does not make a value a box. 200 * (5 + 5 + 5) = 3000.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           object_typed_slot_override_returning_an_object_root_instance_is_not_released_as_a_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(typesWith("Object", "public owned o: Object;", "o := new Object();",
                                     "this.o") +
                           kObjectReaders + mainOf("Derived", 200, kObjectReads)),
                    std::string("3000\n"));
}

// The local leaves its scope by `continue` and, in a callee, by an early `return`.
// 100 iterations reach the sum: 100 * (7 + 7) = 1400.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           local_holding_a_class_override_result_leaving_scope_by_continue_and_by_early_return_spec_28_9_v0_361) {
    const std::string first = R"BZL(
class Q
  public static method First(b: Base): int
    var u := b.Get();
    if u.Id() > 0 then
      return u.Id();
    end if;
    return 0;
  end First;
end Q;
)BZL";
    const std::string body = R"BZL(
      var u := b.Get();
      if i > 100 then
        continue;
      end if;
      s := s + u.Id() + Q.First(b);
)BZL";
    BEZEL_EXPECT_EQ(runOut(types("IUser") + first + mainOf("Derived", 200, body)),
                    std::string("1400\n"));
}

// The local is captured by a lambda (the closure holds the reference). 200 * 7 = 1400.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           lambda_capturing_a_local_holding_a_class_override_result_spec_28_9_v0_361) {
    const std::string body = R"BZL(
      var u := b.Get();
      var f := lambda() => u.Id();
      s := s + f();
)BZL";
    BEZEL_EXPECT_EQ(runOut(types("IUser") + mainOf("Derived", 200, body)),
                    std::string("1400\n"));
}

// The result is an ARGUMENT of `Console.WriteLine(Object)` and never bound: the temporary is not
// released as a box either. Three lines of the class's default `ToString()`, then the count.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           unbound_class_override_result_passed_to_console_writeline_is_not_released_as_a_box_spec_28_9_v0_361) {
    const std::string body = R"BZL(
      Console.WriteLine(b.Get());
      s := s + 1;
)BZL";
    BEZEL_EXPECT_EQ(runOut(types("IUser") + mainOf("Derived", 3, body)),
                    std::string("M.CUser\nM.CUser\nM.CUser\n3\n"));
}

// The override returns a `string` through the `Object`-typed slot (§28.9: a string is
// runtime-managed and is not a box). A string has no vtable word; the reader's box release wrote
// into the literal's length word (a crash). 200 * (5 + 5 + 5) = 3000.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           object_typed_slot_override_returning_a_string_literal_field_is_not_released_as_a_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(typesWith("Object", "public name: string;", "name := \"hello\";",
                                     "this.name") +
                           kObjectReaders + mainOf("Derived", 200, kObjectReads)),
                    std::string("3000\n"));
}

// The same with a string BUILT at run time, held by the instance: the reader's box release
// decremented the heap string's length word -- one character shorter per read, until the count
// it took the length for reached zero. Every read must see all six characters:
// 200 * 6 = 1200.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           object_typed_slot_override_returning_a_built_string_field_keeps_its_length_spec_28_9_v0_361) {
    const std::string body = R"BZL(
      var u := b.Get();
      s := s + u.ToString().Length;
)BZL";
    BEZEL_EXPECT_EQ(runOut(typesWith("Object", "public name: string;",
                                     "name := \"hello\" + (1).ToString();", "this.name") +
                           mainOf("Derived", 200, body)),
                    std::string("1200\n"));
}

// BOUNDARY CONTROL 1 (green on the base; not expressible in the corpus: a 200-iteration no-leak
// check). The dynamic type is `Base`, so the slot DOES hand back a box each call: the displaced
// box and the last one must still be released. Red under the first attempt at this issue
// (f8c89f00c: a per-local "holds a box" bit that the reassignment left false -- LeakSanitizer,
// 4800 bytes in 200 allocations), and under any guard that answers "not a box" for a box.
// 200 * (3 + 3) = 1200.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           control_reassigned_local_holding_the_base_bodys_box_still_releases_every_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(types("IUser") + mainOf("Base", 200, kReassignedLocal)),
                    std::string("1200\n"));
}

// BOUNDARY CONTROL 2 (green on the base; a 200-iteration no-leak check). The field that is also
// passed by `ref` receives the base body's BOX: the displaced box and the holder's last one must
// still be released. Red under the second attempt at this issue (f0165c75f: the mixed-slot field
// lost its box discipline altogether -- LeakSanitizer, 4800 bytes in 200 allocations).
// 200 * 3 = 600.
BEZEL_TEST(codegen_virtual_box_slot_class_override_10219,
           control_field_also_passed_by_ref_holding_the_base_bodys_box_still_releases_every_box_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(types("IUser") + kHolder + mainOf("Base", 200, kFieldAlsoPassedByRef)),
        std::string("600\n"));
}
