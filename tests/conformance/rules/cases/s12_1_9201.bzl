//! case: s12_1_9201
//! doc: spec
//! section: 12.1
//! title: an override returning another enumerator class is reached by for-in, Where, Select, First, Any
//! rule: To override a virtual member in a derived class, mark the matching member `override`.
//! cites: 12.1, 29.2, 29.1
//! expect: run
//! output: 7400
//!   True
//! notes: Harvested from the #9868 review (probe p3_diff_enum_class). The probe's made-count line is
//!   dropped: how many enumerators a LINQ operator opens is not pinned.
module Conf;
public class Counts
  public static made: int := 0;
  public static freed: int := 0;
end Counts;
public class EnA: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end EnA;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end EnB;
public class BaseSrc: IEnumerable<int>
  public constructor() end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnA();
  end GetEnumerator;
end BaseSrc;
public class DerivedSrc: BaseSrc
  public constructor() end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end DerivedSrc;
public class Program
  public static method Total(xs: IEnumerable<int>): int
    var t := 0;
    for var x in xs do t := t + x; end for;
    return t + xs.Count();
  end Total;
  public static method Main()
    var acc := 0;
    for var k in 0..<100 do
      var a: BaseSrc := new DerivedSrc();
      acc := acc + Total(a);
      var d: IEnumerable<int> := a;
      acc := acc + d.Where(lambda(x) => x > 10).Sum();
      acc := acc + d.Select(lambda(x) => x + 1).First();
      if d.Any() then acc := acc + 1; end;
      for var x in d do
        acc := acc + x;
        break;
      end for;
    end for;
    Console.WriteLine(acc);
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
