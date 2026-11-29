//! case: s29_7_9211
//! doc: spec
//! section: 29.7
//! title: an iterator enumerator advanced a few times then disposed explicitly disposes the temporary once
//! rule: in reverse order of establishment, exactly as if the body had exited at the suspension point
//! cites: 29.7, 28.3.11
//! expect: run
//! output: 400
//!   240
//!   True
//!   True
//! notes: Harvested from the #9864 review (r43-rev-c281b-9864, probe p12_double_dispose). The
//!   consumer ends with an explicit `en.Dispose()` (no `using var`), a consuming use, so the
//!   scope end must not dispose it again. The probe's raw SEn count lines are replaced by
//!   `EnNew = EnDel`: how many enumerators `First()` opens is the stdlib's business, that each
//!   is disposed is the rule.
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
  public static method It(): IEnumerable<string>
    for var i in 0..<3 do
      case new SGen("y" + i.ToString(), 2).First().Length of
        2 => do yield return "a"; yield return "b"; end,
        _ => do yield return "c"; end
      end case;
    end for;
  end It;
  public static method Main(): int
    var acc := 0;
    for var r in 0..<200 do
      var en := It().GetEnumerator();
      var j := 0;
      while j < (r mod 5) do
        if en.MoveNext() then acc := acc + en.Current.Length; end;
        j := j + 1;
      end while;
      en.Dispose();
    end for;
    Console.WriteLine(acc);
    Console.WriteLine(Ctr.GenNew);
    Console.WriteLine(Ctr.GenNew = Ctr.GenDel);
    Console.WriteLine(Ctr.EnNew = Ctr.EnDel);
    return 0;
  end Main;
end Program;
