//! case: s12_5_9101
//! doc: spec
//! section: 12.5
//! title: three concrete subclasses of an abstract enumerator class, chosen at run time, run their own Current
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, 29.2, 12.1
//! expect: run
//! output: 1000 1000 4 100
//!   1000
//!   70 70 4 7
//!   70
//!   30 30 4 3
//!   30
//!   6 6 3 1
//!   6
//!   True
//! notes: Harvested from the #9898 review (r43-rev-c293-9898, probe p05_three_subs). C1, C2 and C3 override
//!   Current as _i * 100, _i * 7 and _i * 3 and differ in size (an extra string field, two long fields), so a
//!   wrong dynamic class reads past the object. Traces over the elements 1..4: sum 1000, 70, 30; k = 4 is
//!   EnA's 1, 2, 3.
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

public class C1: AbsEn
  private _pad: string := "x";
  public constructor() end constructor;
  public override property Current: int => _i * 100;
end C1;

public class C2: AbsEn
  public constructor() end constructor;
  public override property Current: int => _i * 7;
end C2;

public class C3: AbsEn
  private _a: long := 5;
  private _b: long := 6;
  public constructor() end constructor;
  public override property Current: int => _i * 3;
end C3;

public class Src: IEnumerable<int>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    if _k = 1 then return new C1(); end if;
    if _k = 2 then return new C2(); end if;
    if _k = 3 then return new C3(); end if;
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
    for var k in 1..4 do
      Console.WriteLine(Program.Line(new Src(k)));
      using var s := new Src(k);
      var m := 0;
      for var x in s do m := m + x; end for;
      Console.WriteLine(m);
    end for;
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
