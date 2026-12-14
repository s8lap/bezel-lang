//! case: s28_3_8_9827
//! doc: spec
//! section: 28.3.8
//! title: a capture-free function value narrowed to Object and passed at an argument position is admitted
//! rule: "At every set-erasing position a function value with a non-empty source set is rejected, and a capture-free one is
//!   admitted" (§28.3.8, v0.361) — the *Set-erasing positions* bullet's verdict, with clause 1 naming the route this
//!   program takes: "the `as` itself is the set-erasing position, judged at the conversion whatever then holds its result"
//!   (§28.3.8, v0.361).
//! cites: 28.3.8, 28.3, 12.7, 17.4
//! expect: accept
//! notes: The accepting twin of the argument-position divergence row s28_3_8_9826 — the same `as Object` narrowing at an
//!   argument position, with a capture-free closure, so the conversion is judged at a value with the empty source set. The
//!   accepting twin OF s28_3_8_9826.
module Conf;
// trace: §28.3.8's *Set-erasing positions* bullet states the rule: "At every set-erasing position a function value with a
// non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8, v0.361), and its clause 1 makes the `as`
// whose target is `Object` itself the set-erasing position — "the `as` itself is the set-erasing position, judged at the
// conversion whatever then holds its result" (§28.3.8, v0.361) — so the conversion is judged at whatever value then holds
// its result, and the position the result lands in (here an argument declared `Object?`) does not change the verdict. The
// value converted here is the lambda literal `lambda() => 42`, which captures nothing, so provenance clause 1 gives it
// the empty source set, and the bullet admits a capture-free value at every set-erasing position. §12.7 says the same of
// the same spelling: "while a capture-free `f` is admitted" (§12.7, v0.361).
// The program below is the ARGUMENT-position form of that narrowing: `new Sink((lambda() => 42) as Object)`, the `as`
// conversion landing in the constructor's parameter declared `Object?`.
// MEASURED on this branch's tip (c2808cc1d) with the freshly built build/bezelc: the program compiles, rc=0, with no
// diagnostic — the capture-free lambda narrowed to `Object` at an argument position is ADMITTED, as the bullet requires,
// so the row's verdict (`accept`) and its banked `pass` are correct.
// MUTANT (measured on the same tip): the capture-bearing closure at the SAME argument position with the narrowing DROPPED
// — `new Sink(lambda() => d.Val())`, over the owned scope-bound local `d` — is REFUSED, rc=1, "function value carries
// captured borrow(s) and may not be passed where the parameter is declared Object — Object announces no source set; pass a
// capture-free function value, declare the parameter at a function type, or declare it `scoped` (§28.3 closure bullet,
// *Set-erasing positions*, v0.330)": the row's observable (admitted, rc=0) differs from the mutant's (refused, rc=1), so
// the compiler's set-erasing predicate does fire at this argument position and the row's own observable is a real
// observation of it. The mutant that differs from this row's program in the capture-freeness ALONE — the capture-bearing
// closure at the same position WITH the narrowing, `new Sink((lambda() => d.Val()) as Object)` — is ADMITTED today, rc=0,
// which is the #8772 divergence the paired reject row s28_3_8_9826 records; this row is the arm a #8772 fix must NOT
// over-refuse, so its verdict stays an ADMISSION.
// VACUITY CONTROL: a file containing only `module Conf;` also compiles rc=0, which is why the body must carry the
// narrowing itself — it does, so a compiler that refused every `as Object` narrowing of a function value would turn this
// row red.
// SHAPE: the row stays a `lib` case, so the compile succeeding IS the assertion. A body carrying a `Main` entry point
// would make the case program-shaped, and the corpus's linter admits a program-shaped case only as an `expect: run` row
// with a `stdout:`/`output:` header — an `accept` row may not carry a `Main` entry point at all (corpus.py: "so it can
// check what it prints"). This row's verdict is an ADMISSION, so the narrowing is exercised inside a method instead —
// the shape of the shipped sibling s28_3_8_9825.
public class Sink
  public constructor(o: Object?)
  end constructor;
end Sink;

public class Arg
  public method M()
    using var s := new Sink((lambda() => 42) as Object);
  end M;
end Arg;
