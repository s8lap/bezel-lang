//! case: s28_3_1_9100
//! doc: spec
//! section: 28.3.1
//! title: a fresh source in a while condition is disposed per condition evaluation, not accumulated
//! rule: Conditions and guards are per-evaluation boundaries: temporaries never accumulate across
//!   iterations.
//! cites: 28.3.11, 28.2, 21.3
//! expect: run
//! output: 690
//!   890
//!   890
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p32_while_cond). Each evaluation of
//!   the condition `new SGen("w" + i, 2).First().Length > k` produces a source and is its own boundary.
//!   For each i the loop runs k from 0 up to len("w" + i) (2 for 10 values, 3 for 90, 4 for 100), which
//!   is 20 + 270 + 400 = 690 increments in total, and the condition is evaluated one more time than the
//!   body runs per i, so 690 + 200 = 890 evaluations: GenNew = GenDel = 890.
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
      var k := 0;
      while new SGen("w" + i.ToString(), 2).First().Length > k do k := k + 1; end while;
      acc := acc + k;
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
