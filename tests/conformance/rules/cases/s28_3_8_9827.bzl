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
//! notes: The accepting twin of the argument-position divergence row s28_3_8_9826 — the same program with a
//!   capture-free closure, so the `as Object` conversion is judged at a value with the empty source set. The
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
// MEASURED on the staging tip (ea8020407, and again on the rebased tip with a freshly built bezelc): the program compiles,
// rc=0. The mutant — the same program with the closure capturing the owned scope-bound local `d`,
// `new Sink((lambda() => d.Val()) as Object)` — is the spec's REJECT but is ADMITTED today, rc=0, which is the #8772
// divergence the paired reject row s28_3_8_9826 records; the same closure passed WITHOUT the narrowing is REFUSED, rc=1,
// "function value carries captured borrow(s) and may not be passed where the parameter is declared Object".
public class Sink
  public constructor(o: Object?)
  end constructor;
end Sink;

