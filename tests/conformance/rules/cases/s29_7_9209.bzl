//! case: s29_7_9209
//! doc: spec
//! section: 29.7
//! title: an iterator catching a throw outside its yielding case arm disposes every temporary once
//! rule: in reverse order of establishment, exactly as if the body had exited at the suspension point
//! cites: 29.7, 29.6, 28.3.11
//! expect: run
//! output: 2275
//!   972
//!   True
//!   True
//! notes: Harvested from the #9864 review (r43-rev-c281b-9864, probe p04_throw_caught_inside). The
//!   try with a catch holds no yield (§29.6); the yields sit outside it. The probe's raw SEn
//!   count lines are replaced by `EnNew = EnDel`: how many enumerators `First()` opens is the
//!   stdlib's business, that each is disposed is the rule.
module Conf;
public class Ctr
  public static GenNew: int := 0;
  public static GenDel: int := 0;
  public static EnNew: int := 0;
  public static EnDel: int := 0;
end Ctr;
public class SEn: IEnumerator<string>
  private _i: int := 0;
  private _n: int;
  private _v: string;
  public constructor(v: string, n: int) _v := v; _n := n; Ctr.EnNew := Ctr.EnNew + 1; end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
  destructor
    Ctr.EnDel := Ctr.EnDel + 1;
  end destructor;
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
public class Fin
  public static N: int := 0;
end Fin;
public class Program
  public static method Thrower(i: int): int
    if i mod 2 = 0 then throw new InvalidOperationException("x"); end;
    return 1;
  end Thrower;
  public static method It(): IEnumerable<string>
    for var i in 0..<4 do
      var t := 0;
      try
        case new SGen("y" + i.ToString(), 2).First().Length of
          2 => t := Thrower(i),
          _ => t := 5
        end case;
      catch InvalidOperationException => t := 7;
      end try;
      yield return "t" + t.ToString();
      case new SGen("z" + i.ToString(), 2).First().Length of
        2 => do
          yield return "a";
          try t := Thrower(i); catch InvalidOperationException => t := 9; end try;
          yield return "b" + t.ToString();
        end,
        _ => do yield return "c"; end
      end case;
    end for;
  end It;
  public static method Main(): int
    var acc := 0;
    for var r in 0..<200 do
      var k := 0;
      for var s in It() do k := k + 1; acc := acc + s.Length; if k > (r mod 13) then break; end; end for;
    end for;
    Console.WriteLine(acc);
    Console.WriteLine(Ctr.GenNew);
    Console.WriteLine(Ctr.GenNew = Ctr.GenDel);
    Console.WriteLine(Ctr.EnNew = Ctr.EnDel);
    return 0;
  end Main;
end Program;
