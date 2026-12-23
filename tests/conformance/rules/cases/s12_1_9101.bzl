//! case: s12_1_9101
//! doc: spec
//! section: 12.1
//! title: a concrete enumerator base with a virtual Current and a subclass override runs the override
//! rule: To override a virtual member in a derived class, mark the matching member `override`.
//! cites: 12.1, 29.2, 12.5
//! expect: run
//! output: 10 10 4 1
//!   10
//!   100 100 4 10
//!   100
//!   6 6 3 1
//!   6
//!   True
//! notes: Harvested from the #9898 review (r43-rev-c293-9898, probe p06_concrete_base_override). BEn is
//!   concrete with a virtual Current (_i); DEn overrides it as _i * 10. For k = 1 the elements are 1..4 (sum
//!   10, first 1); for k = 2 the override gives 10..40 (sum 100, first 10); k = 3 is EnA. The abstract AbsEn
//!   in scope must not be picked.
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

public class BEn: IEnumerator<int>
  protected _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public virtual property Current: int => _i;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end BEn;

public class DEn: BEn
  private _pad: string := "y";
  public constructor() end constructor;
  public override property Current: int => _i * 10;
end DEn;

public class Src: IEnumerable<int>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    if _k = 1 then return new BEn(); end if;
    if _k = 2 then return new DEn(); end if;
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
