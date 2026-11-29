//! case: s29_2_9101
//! doc: spec
//! section: 29.2
//! title: an enumerator class with a private constructor and a static factory is driven by a for
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance), the desugaring is:
//! cites: 29.2, 12.5
//! expect: run
//! output: 100 100 4 10
//!   100
//!   6 6 3 1
//!   6
//!   True
//! notes: Harvested from the #9898 review (r43-rev-c293-9898, probe p03_private_ctor). FEn has a private
//!   constructor and a static Make factory, so it is still a concrete class whose instances exist: Current is
//!   _i * 10, elements 10, 20, 30, 40 (sum 100, count 4, first 10); k = 2 yields EnA's 1, 2, 3. The abstract
//!   AbsEn in scope must not be picked.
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

public class FEn: IEnumerator<int>
  private _i: int := 0;
  private constructor() Counts.made := Counts.made + 1; end constructor;
  public static method Make(): owned FEn
    return new FEn();
  end Make;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i * 10;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end FEn;

public class Src: IEnumerable<int>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    if _k = 1 then return FEn.Make(); end if;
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
