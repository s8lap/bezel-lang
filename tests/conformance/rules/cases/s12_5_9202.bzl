//! case: s12_5_9202
//! doc: spec
//! section: 12.5
//! title: two concrete subclasses of an abstract GetEnumerator each run their own override
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, 12.1, 29.2
//! expect: run
//! output: 1030
//!   1000
//!   30
//!   4
//!   True
//! notes: Harvested from the #9868 review (probe p6c_abstract_concrete_enum), loop trimmed to 100.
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
public class ConcEn: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i * 100;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end ConcEn;
public abstract class ASrc: IEnumerable<int>
  public constructor() end constructor;
  public abstract method GetEnumerator(): owned IEnumerator<int>;
end ASrc;
public class S1: ASrc
  public constructor() end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new ConcEn();
  end GetEnumerator;
end S1;
public class S2: ASrc
  public constructor() end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end S2;
public class Program
  public static method Main()
    for var k in 0..<100 do
      var a: ASrc := new S1();
      var b: ASrc := new S2();
      var d: IEnumerable<int> := a;
      var n := 0;
      for var x in a do n := n + x; end for;
      for var x in b do n := n + x; end for;
      if k = 0 then
        Console.WriteLine(n);
        Console.WriteLine(d.Sum());
        Console.WriteLine(b.Sum());
        Console.WriteLine(d.Count());
      else
        var s := d.Sum() + b.Sum() + a.Count();
      end;
    end for;
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
