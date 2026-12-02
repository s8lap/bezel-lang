//! case: s22_16_9910
//! doc: spec
//! section: 22.16
//! title: invariant clauses over a generic class are bool expressions and are admitted
//! rule: The expression must be of type `bool`
//! cites: 22.16
//! expect: run
//! output: 7
//! issue: 10057
//! notes: Harvested by R44 h09 from the m50a review probe; verdict traced from the cited sentence.
module Conf;
// trace: Each invariant expression (a comparison, an `or` of comparisons, an equality) has type bool, so the clauses are admitted at every instantiation. Bounded<int> and Bounded<string> are constructed with cap 4; the invariants hold; Main prints 7.

public class Bounded<T>
  private owned _items: Array<T>;
  private _cap: int;
  public constructor(cap: int) _items := new Array<T>(); _cap := cap; end constructor;
  invariant(_items.Count >= 0);
  invariant(_items.Count <= _cap or _cap < 0);
  invariant(_cap = _cap);
  public static method Main(): int
    var s := new Bounded<int>(4);
    var t := new Bounded<string>(4);
    Console.WriteLine(7);
    return 0;
  end Main;
end Bounded;
