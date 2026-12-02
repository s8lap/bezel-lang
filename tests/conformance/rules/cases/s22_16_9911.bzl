//! case: s22_16_9911
//! doc: spec
//! section: 22.16
//! title: invariant clauses that call a pure bool method are admitted
//! rule: The expression must be of type `bool`
//! cites: 22.16
//! expect: run
//! output: 3
//! issue: 10057
//! notes: Harvested by R44 h09 from the m50b review probe; verdict traced from the cited sentence.
module Conf;
// trace: IsOk() is a pure method returning bool, so `invariant(IsOk());` and `invariant(this.IsOk());` are bool expressions. new C(5): _n > 0 holds. Main prints 3.

public class C
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  pure method IsOk(): bool => _n > 0;
  invariant(IsOk());
  invariant(this.IsOk());
  public static method Main(): int
    var c := new C(5);
    Console.WriteLine(3);
    return 0;
  end Main;
end C;
