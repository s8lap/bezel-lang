//! case: s14_2_9820
//! doc: spec
//! section: 14.2
//! title: a read of a getter-bodied property through a bound IHas<string> yields a
//!   string
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless
//!   of which conformance category T belongs to
//! cites: 14.2
//! expect: run
//! output: 3
//!   3
//!   3
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   M_bound_string_field).
module Conf;
// trace: E: IHas<string> exposes P: string (T := string); r is the string abc, of Length 3, on each of the three iterations.
public interface IHas<T>
  readonly property P: T;
end IHas;
public class CS: IHas<string>
  protected _v: string;
  public constructor(v: string) _v := v; end constructor;
  public property P: string
    get => do
      return _v;
    end;
  end P;
end CS;

public class Program
  static method ViaB<E>(e: E): int where E: IHas<string>
    var r := e.P;
    return r.Length;
  end ViaB;
  public static method Main()
    for var i in 0 ..< 3 do
      using var d := new CS("abc");
      Console.WriteLine(Program.ViaB(d));
    end for;
  end Main;
end Program;
