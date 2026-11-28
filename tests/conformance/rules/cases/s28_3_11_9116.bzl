//! case: s28_3_11_9116
//! doc: spec
//! section: 28.3.11
//! title: a fresh source read for the message of a thrown exception is disposed once
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 21.8, 28.2
//! expect: run
//! output: 690
//!   200
//!   200
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p23_throw_with_element). Each pass
//!   throws an InvalidOperationException whose message is the source's First() ("m" + i). The handler
//!   adds the message length, so acc = 20 + 270 + 400 = 690, and every one of the 200 sources is
//!   disposed once: GenNew = GenDel = 200.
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
        throw new InvalidOperationException(new SGen("m" + i.ToString(), 1).First());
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
