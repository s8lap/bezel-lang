//! case: s12_4_9201
//! doc: spec
//! section: 12.4
//! title: a sealed override of a virtual GetEnumerator is what for, Sum, Count and ToArray reach
//! rule: A `sealed override` names a virtual member to override
//! cites: 12.4, 12.1, 29.2
//! expect: run
//! output: 30
//!   30
//!   4
//!   2
//!   True
//! notes: Harvested from the #9868 review (r43-rev-c287-9868, probe p1_sealed_override), loop
//!   trimmed to 100 and the Box field dropped. The base GetEnumerator would give EnA (6, 3).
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
public class Mid: BaseSrc
  public constructor() end constructor;
  public sealed override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end Mid;
public class Leaf: Mid
  public constructor() end constructor;
end Leaf;
public class Program
  public static method Main()
    for var k in 0..<100 do
      var a: BaseSrc := new Leaf();
      var d: IEnumerable<int> := a;
      var m: Mid := new Mid();
      var e: IEnumerable<int> := m;
      if k = 0 then
        Console.WriteLine(d.Sum());
        Console.WriteLine(e.Sum());
        Console.WriteLine(d.Count() + e.Count());
        Console.WriteLine(d.ToArray().Count);
      else
        var s := d.Sum() + e.Sum() + d.Count();
      end;
    end for;
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
