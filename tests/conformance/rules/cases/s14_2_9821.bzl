//! case: s14_2_9821
//! doc: spec
//! section: 14.2
//! title: a read of a getter-bodied property through a bound IHas<Cx> yields a Cx
//!   whose field is readable
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless
//!   of which conformance category T belongs to
//! cites: 14.2
//! expect: run
//! output: 2
//!   2
//!   2
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   M_bound_class_field).
module Conf;
// trace: E: IHas<Cx> exposes P: Cx; r.V is cc, of Length 2, on each of the three iterations.
public class Cx
  public V: string := "cc";
  public constructor() end constructor;
end Cx;
public interface IHas<T>
  readonly property P: T;
end IHas;
public class CS: IHas<Cx>
  protected _v: Cx;
  public constructor(v: Cx) _v := v; end constructor;
  public property P: Cx
    get => do
      return _v;
    end;
  end P;
end CS;
public class Program
  static method ViaB<E>(e: E): int where E: IHas<Cx>
    var r := e.P;
    return r.V.Length;
  end ViaB;
  public static method Main()
    for var i in 0 ..< 3 do
      using var d := new CS(new Cx());
      Console.WriteLine(Program.ViaB(d));
    end for;
  end Main;
end Program;
