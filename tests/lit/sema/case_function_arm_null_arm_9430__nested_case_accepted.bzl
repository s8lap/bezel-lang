// Regression row for #9430 — PIN row (REJECTED pre-fix, ACCEPTED post-fix).
//
// The issue's repro shape, NESTED: an inner `case` whose arms are a
// FUNCTION-typed value and a bare `null`, inside an outer `case` whose arms
// are that inner value and a bare `null`.
//
// §19 *Expression-position type* (v0.360): "the construct's type is the
// left-fold of its arm-body types under the §20 common-type rule" — so the
// OUTER construct's arms are the inner construct's type (`((int) -> int)?`)
// and the bare `null`, and §20 *Bare `null`* lifts the common type of the
// non-`null` arms to its nullable form: `((int) -> int)?` again.
//
// Pre-fix the inner join was `Object?`, so the outer join was `Object?` too
// and the call on the joined value was rejected:
//
//   error: cannot call a value of type `?Object` — only function-typed values
//   are callable (§27.7)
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
    var a := (case k of 0 => (case k of 0 => f, _ => null), _ => null);
    if a <> null then Console.WriteLine(a(1)); end if;
    return 0;
  end Main;
end Program;

// NODIAG-NOT: error
// NODIAG-NOT: warning
// NODIAG-NOT: §
