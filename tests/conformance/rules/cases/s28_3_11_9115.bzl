//! case: s28_3_11_9115
//! doc: spec
//! section: 28.3.11
//! title: a fresh source inside a throw operand of ?? in a declaration is disposed on the throwing passes
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in
//!   reverse production order — on the normal edge as on the exception edge, where the pass runs during
//!   unwinding.
//! cites: 28.3.1, 17.12, 28.2
//! expect: run
//! output: 545
//!   100
//!   100
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p38_decl_coalesce_throw). On the
//!   100 even passes o is "zz" and s has length 2 (total 200). On the 100 odd passes the right operand
//!   throws an InvalidOperationException whose message is the source's First() ("t" + i): the handler
//!   adds its length, 345 over the odd i (5 * 2 + 45 * 3 + 50 * 4). acc = 545, the source is produced
//!   only on the odd passes and disposed once on the exception edge: GenNew = GenDel = 100.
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
      try
        var o: string? := null;
        if i mod 2 = 0 then o := "zz"; end;
        var s := o ?? throw new InvalidOperationException(new SGen("t" + i.ToString(), 1).First());
        acc := acc + s.Length;
      catch
        var e: InvalidOperationException => do acc := acc + e.Message.Length; end
      end try;
    end for;
    Console.WriteLine(acc.ToString());
    Console.WriteLine(Ctr.GenNew.ToString());
    Console.WriteLine(Ctr.GenDel.ToString());
    return 0;
  end Main;
end Program;
