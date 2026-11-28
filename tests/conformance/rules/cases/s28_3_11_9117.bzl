//! case: s28_3_11_9117
//! doc: spec
//! section: 28.3.11
//! title: fresh sources read in async declarations and awaited arguments are disposed once
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 30.5, 28.2
//! expect: run
//! output: 2070
//!   600
//!   600
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p40_async_decl). Each of the 200
//!   passes reads three fresh sources inside an async body: as the awaited argument, as a declaration
//!   initializer, and as an addend. Each contributes the length of "a" / "b" / "c" + i, so acc = 3 *
//!   690 = 2070, and 600 sources are produced and disposed once each: GenNew = GenDel = 600.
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

public class A
  public static async method Len(s: string): Task<int>
    return s.Length;
  end Len;

  public static async method Run(): Task<int>
    var acc := 0;
    for var i in 0 ..< 200 do
      var n := await A.Len(new SGen("a" + i.ToString(), 2).First());
      acc := acc + n;
      var s := new SGen("b" + i.ToString(), 2).First();
      var m := await A.Len(s);
      acc := acc + m + new SGen("c" + i.ToString(), 2).Last().Length;
    end for;
    return acc;
  end Run;
end A;

public class Program
  public static method Main(): int
    Console.WriteLine(A.Run().Result.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
