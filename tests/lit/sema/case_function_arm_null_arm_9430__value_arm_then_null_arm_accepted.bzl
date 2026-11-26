// Regression row for #9430 — PIN row (REJECTED pre-fix, ACCEPTED post-fix).
//
// The issue's own repro, verbatim: a `case` expression whose arms are a
// FUNCTION-typed value and a bare `null`.
//
// §20 *Bare `null`* (v0.360): "A bare `null` branch likewise imposes no
// constraint of its own: it target-types to the **nullable form** of the other
// branches' common type". §19 *Expression-position type* (v0.360) makes the
// `case` construct's type "the left-fold of its arm-body types under the §20
// common-type rule". The other arm here is `(int) -> int`, so the join is
// `((int) -> int)?` (§27.2 *Nullable function types*) — NOT `Object?`.
//
// Pre-fix, `ExprTC::typeCase` folded the `null` arm's `Object?` placeholder
// through the common-type function, the join was `Object?`, and the call on
// the joined value was rejected:
//
//   error: cannot call a value of type `?Object` — only function-typed values
//   are callable (§27.7)
//
// Post-fix it types `((int) -> int)?`, the null check narrows it (§7.4), and
// the program is well-typed.
//
// Related: §27.1/§27.2 (v0.360) function types and their nullable form,
// §7.4 (v0.360) null narrowing, §19.2 (v0.360) arm-meet.

// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
public class Program
  public static method Main(): int
    var k := 0;
    var f: (int) -> int := lambda(x: int): int => x + 100;
    var a := (case k of 0 => f, _ => null);
    if a <> null then Console.WriteLine(a(1)); end if;
    return 0;
  end Main;
end Program;

// NODIAG-NOT: error
// NODIAG-NOT: warning
// NODIAG-NOT: §
