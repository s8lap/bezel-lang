//! case: s28_3_11_9118
//! doc: spec
//! section: 28.3.11
//! title: a fresh source read before a later operand throws is disposed during the unwind
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding
//!   by the same implicit `try`/`finally` mechanism as named locals
//! cites: 28.3.1, 28.2, 22.5
//! expect: run
//! output: 200
//!   True
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p03_later_operand_throws). Boom
//!   throws on every pass, caught, adding 1 to acc, so acc = 200. The source is produced before or
//!   never, depending on operand order, which this case does not assert; whatever was produced is
//!   disposed once, so GenNew = GenDel and the last line is True. No count is printed, only the
//!   equality.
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
  public static method Boom(i: int): int
    throw new InvalidOperationException("b");
  end Boom;

  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      try
        acc := acc + new SGen("x" + i.ToString(), 2).First().Length + Boom(i);
      catch
        InvalidOperationException => do acc := acc + 1; end
      end try;
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine((Ctr.GenNew = Ctr.GenDel).ToString());
    return 0;
  end Main;
end Program;
