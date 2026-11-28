//! case: s28_3_11_9114
//! doc: spec
//! section: 28.3.11
//! title: a fresh source in one arm of a case expression is produced only on the passes that select that arm
//! rule: a temporary whose producing subexpression never ran was never produced
//! cites: 28.3.1, 19.1, 28.2
//! expect: run
//! output: 545
//!   100
//!   100
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p34_case_expr_do_arm). The case
//!   expression selects 0 on the 100 even passes and `_` on the 100 odd passes. Even passes add len("c"
//!   + i) over even i, which is 5 * 2 + 45 * 3 + 50 * 4 = 345; odd passes add 2 each, 200. acc = 545.
//!   The source is produced only when arm 0 runs: GenNew = GenDel = 100.
module Conf;

public class Ctr
  public static GenNew: int := 0;
  public static GenDel: int := 0;
end Ctr;

public class SEn: IEnumerator<string>
  private _i: int := 0;
  private _n: int;
  private _v: string;
  public constructor(v: string, n: int) _v := v; _n := n; end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
end SEn;

public class SGen: IEnumerable<string>
  private _v: string;
  private _n: int;
  public constructor(v: string, n: int) _v := v; _n := n; Ctr.GenNew := Ctr.GenNew + 1; end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new SEn(_v, _n);
  end GetEnumerator;
  destructor
    Ctr.GenDel := Ctr.GenDel + 1;
  end destructor;
end SGen;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      acc := acc + (case i mod 2 of 0 => new SGen("c" + i.ToString(), 2).First().Length, _ => 2);
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
