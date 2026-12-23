//! case: s11_7_9101
//! doc: spec
//! section: 11.7
//! title: the concrete leaves of a closed enumerator root are driven by a for, never the closed root
//! rule: a class that cannot be instantiated directly and cannot be inherited from outside the declaring module
//! cites: 11.7, 29.2, 19.6
//! expect: run
//! output: 1000 1000 4 100
//!   1000
//!   70 70 4 7
//!   70
//!   6 6 3 1
//!   6
//!   True
//! notes: Harvested from the #9898 review (r43-rev-c293-9898, probe p04_closed_root). CEn is a closed
//!   abstract root and cannot be instantiated; CL1 (Current = _i * 100) and the sealed CL2 (Current = _i * 7)
//!   are its concrete leaves. k = 1: 100..400, sum 1000, first 100; k = 2: 7, 14, 21, 28, sum 70, first 7; k
//!   = 3: EnA's 1, 2, 3.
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

public abstract class AbsEn: IEnumerator<int>
  protected _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public abstract readonly property Current: int;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end AbsEn;

public closed class CEn: IEnumerator<int>
  protected _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public abstract readonly property Current: int;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end CEn;

public class CL1: CEn
  public constructor() end constructor;
  public override property Current: int => _i * 100;
end CL1;

public sealed class CL2: CEn
  public constructor() end constructor;
  public override property Current: int => _i * 7;
end CL2;

public class Src: IEnumerable<int>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    if _k = 1 then return new CL1(); end if;
    if _k = 2 then return new CL2(); end if;
    return new EnA();
  end GetEnumerator;
end Src;

public class Program
  private static method Line(d: IEnumerable<int>): string
    var n := 0;
    for var x in d do n := n + x; end for;
    return n.ToString() + " " + d.Sum().ToString() + " " + d.Count().ToString() + " " + d.First().ToString();
  end Line;

  public static method Main()
    for var k in 1..3 do
      Console.WriteLine(Program.Line(new Src(k)));
      using var s := new Src(k);
      var m := 0;
      for var x in s do m := m + x; end for;
      Console.WriteLine(m);
    end for;
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
