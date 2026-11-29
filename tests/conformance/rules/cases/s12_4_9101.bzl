//! case: s12_4_9101
//! doc: spec
//! section: 12.4
//! title: a sealed concrete enumerator class is still driven by a for over its source, beside an abstract one
//! rule: `sealed` on a class prevents inheritance from that class:
//! cites: 12.4, 29.2, 12.5
//! expect: run
//! output: 100 100 4 10
//!   100
//!   6 6 3 1
//!   6
//!   True
//! notes: Harvested from the #9898 review (r43-rev-c293-9898, probe p01_sealed). Sealing forbids derivation,
//!   not instantiation, so the sealed SEn is what Src.GetEnumerator returns for k = 1: elements 10, 20, 30,
//!   40, sum 100, count 4, first 10. For k = 2 the unrelated EnA yields 1, 2, 3 (sum 6, count 3, first 1).
//!   Each line is the for-loop total, Sum, Count, First through an IEnumerable<int> view, then the total
//!   through a for over the class-typed local. Every enumerator made is freed (True). The abstract AbsEn in
//!   scope is what base picked instead.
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
  public abstract property Current: int;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end AbsEn;

public sealed class SEn: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i * 10;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end SEn;

public class Src: IEnumerable<int>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    if _k = 1 then return new SEn(); end if;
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
    for var k in 1..2 do
      Console.WriteLine(Program.Line(new Src(k)));
      using var s := new Src(k);
      var m := 0;
      for var x in s do m := m + x; end for;
      Console.WriteLine(m);
    end for;
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
