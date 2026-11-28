//! case: s28_3_11_9112
//! doc: spec
//! section: 28.3.11
//! title: a fresh source in the right operand of ?? is produced only on the passes where the left is null
//! rule: a temporary whose producing subexpression never ran was never produced
//! cites: 28.3.1, 17.2, 28.2
//! expect: run
//! output: 545
//!   100
//!   100
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p05b_short_circuit_coalesce). `??`
//!   evaluates its right operand only when the left is null (17.2). On the 100 even passes o is "zz"
//!   (length 2, total 200) and no source is produced; on the 100 odd passes the source is produced and
//!   First() is "c" + i, whose lengths over the odd i are 5 * 2 + 45 * 3 + 50 * 4 = 345. acc = 545 and
//!   GenNew = GenDel = 100.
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
      var o: string? := null;
      if i mod 2 = 0 then o := "zz"; end;
      acc := acc + (o ?? new SGen("c" + i.ToString(), 2).First()).Length;
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
