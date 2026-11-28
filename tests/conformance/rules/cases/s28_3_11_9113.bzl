//! case: s28_3_11_9113
//! doc: spec
//! section: 28.3.11
//! title: a fresh source read inside a binding atom clause is disposed once and the bound string stays valid
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 17.15, 28.2
//! expect: run
//! output: 690
//!   200
//!   200
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p33_binding_atom). The atom `(var s
//!   := new SGen(..).First(); s.Length)` binds s to a string (runtime-managed, 28.9) and yields its
//!   length; the source temporary is disposed at the end of its full expression. acc = the sum of
//!   len("b" + i) over i = 0..199 = 20 + 270 + 400 = 690 and GenNew = GenDel = 200. Nothing is asserted
//!   about whether the disposal falls at the atom or at the statement.
module Conf;

public class Ctr
  public static GenNew: int := 0;
  public static GenDel: int := 0;
end Ctr;

public class SEn: IEnumerator<string>
  private _i: int := 0;
  private _n: int;
  private _v: string;
  public constructor(v: string, n: int) _v := v; _n := n; end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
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

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      acc := acc + (var s := new SGen("b" + i.ToString(), 2).First(); s.Length);
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
