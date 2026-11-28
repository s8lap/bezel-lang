//! case: s28_3_11_9111
//! doc: spec
//! section: 28.3.11
//! title: a fresh source behind a short-circuited and operand is produced only on the passes that evaluate it
//! rule: a temporary whose producing subexpression never ran was never produced
//! cites: 28.3.1, 17.2, 28.2
//! expect: run
//! output: 100
//!   100
//!   100
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p05_short_circuit_and). `and` does
//!   not evaluate its right operand when the left is False (17.2), so the source is produced only on
//!   the 100 even passes; there First().Length > 0 holds every time, so acc is 100. A temporary whose
//!   producing subexpression never ran was never produced, and each produced one is disposed once:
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
      if i mod 2 = 0 and new SGen("s" + i.ToString(), 2).First().Length > 0 then acc := acc + 1; end;
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
