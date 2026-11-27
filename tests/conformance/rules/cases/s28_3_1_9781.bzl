//! case: s28_3_1_9781
//! doc: spec
//! section: 28.3.1
//! title: a lambda argument reading the binding consumed by an earlier owning literal argument is
//!   rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 27.5
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9669 review (r43-rev-c158-9669, probe
//!   h_reject_stmt_lambda_after_literal). The literal [p] is the first argument and consumes p
//!   (K3.1); the lambda is the later argument and its body reads p.v, a read of a moved-from
//!   binding on every path (the callee runs the lambda only after taking xs). The compiler
//!   accepted this on base and the binary faulted under ASan. This is the weakest reject of the
//!   batch: the spec states no sentence for a capture of a moved-from binding by name, so the
//!   verdict rests on the K3.1 row alone. Accepting twin: s28_3_1_9782.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Fn(owned xs: OwningArray<Pt>, f: () -> int): int
    using var hold := move xs;
    return hold.Count + f();
  end Fn;

  public static method Main(): int
    var p := new Pt(8);
    var r := Program.Fn([p], lambda() => p.v);
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
