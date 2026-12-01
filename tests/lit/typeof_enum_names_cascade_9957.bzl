// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %not %bezelc -c %s 2>&1 | grep -c "typeof_enum_names_cascade_9957.bzl:" | FileCheck --check-prefix=ONE %s
// RUN: %not %bezelc -c %s 2>&1 | grep -c "reflection is not yet implemented" | FileCheck --check-prefix=TYPEOF %s
//
// fix #9957 (§17.10 / §8.1 / §22.6, stdlib §9.6, v0.361): a FAILED
// `typeof(E).EnumNames` element must not be followed by a CASCADE arity
// diagnostic on the loop variable.
//
// THE DEFECT (measured on the pre-fix base). This repro drew TWO error lines
// for ONE mistake:
//
//   9:21: reflection is not yet implemented: 'typeof' (§17.10, #3819, #4630); deferred pending System.Reflection §11
//   10:10: the universal `Object.Equals` member takes 1 argument(s) but the call supplies 2 (§8.1)
//
// The FIRST is correct and STAYS: §17.10's `typeof` is a known gap — the
// `Type` lattice of stdlib §2.13 has no compiler support (#3819 / #4630) — so
// the program is refused there.
//
// The SECOND is a follow-on. With `typeof(Day).EnumNames` typeless, the `for`
// loop variable has no usable type either, and the member call on it fell
// back to the §8.1 universal `Object` surface, whose `Equals` takes ONE
// argument. So a perfectly ordinary two-argument `string.Equals(other:
// string?, ignoreCase: bool): bool` (stdlib §9.6) was reported as a wrong
// arity. TWO diagnostics for ONE mistake, and the second blamed arity for the
// first one's failure — the author of the report read it as their own wrong
// call and rewrote a correct one before finding the real cause.
//
// THE FIX (one narrow suppression, no admission change). The §8.1
// universal-surface arity check now skips a receiver whose type did not
// resolve. `TypeRef::Kind::Error` is the "resolution failed; suppress cascade
// diagnostics" sentinel, and an expression with no recorded type at all is
// the same situation: §22.6's rule (a call that binds no declared form of the
// member is a compile error) cannot be applied to a value the compiler has no
// type for — the arity it would report is the UNIVERSAL surface's, not the
// receiver's. The program is still REFUSED, so the admission surface is
// unchanged: ONE mistake, ONE diagnostic, at the real location.
//
// ⚠ WHICH DIRECTIVE IS LOAD-BEARING. The `FileCheck` pair below is: the
// `CHECK` pins the §17.10 diagnostic's text at its real line:column, and the
// `CHECK-NOT` pins the ABSENCE of the §8.1 universal-arity cascade. The two
// `grep -c` lines carry a DIFFERENT and weaker property: they pin the COUNT
// (one diagnostic in this file, one `typeof` refusal), which a
// `FileCheck` directive cannot do — a `CHECK` matches the FIRST occurrence and
// moves on, so it cannot tell one from two.
//
// The absence half is asserted with `CHECK-NOT` and NOT with a `grep -c`
// zero: `grep -c` exits 1 on no match and lit's shell reports that stage's
// status before FileCheck ever sees the `0`, so a zero-count assertion would
// fail for the wrong reason. It is NON-VACUOUS because the two counts above
// are positive numbers by construction — one diagnostic IS present at a known
// line, so the absence is a real assertion about a populated stream.
//
// The two counts are of the DIAGNOSTIC lines this file draws: the driver's
// render form is "<path>:<line>:<col>: <message>" with the severity prefix
// only on warnings ("warning: "), so a count of this file's own path is a
// count of this file's diagnostics. The program draws no warnings, so the two
// counts are the count of ERRORS.
//
// CHECK: typeof_enum_names_cascade_9957.bzl:72:21: reflection is not yet implemented: 'typeof' (§17.10, #3819, #4630); deferred pending System.Reflection §11
// CHECK-NOT: the universal `Object.Equals` member takes
// ONE: 1
// TYPEOF: 1

module Probe.TypeofEquals;

enum Day
  Mon, Tue;
end Day;

public class Program
  public static method Main()
    for var name in typeof(Day).EnumNames do
      if name.Equals("mon", ignoreCase := true) then
        Console.WriteLine(name);
      end;
    end;
  end Main;
end Program;
