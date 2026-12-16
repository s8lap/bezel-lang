//! case: s14_2_9822
//! doc: spec
//! section: 14.2
//! title: a method of IHas<string> called through a bound returns a string
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless
//!   of which conformance category T belongs to
//! cites: 14.2
//! expect: run
//! output: abc
//! issue: 10602
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   ctl_10602_method_twin_through_bound (admitting twin of the property
//!   cases)).
module Conf;
// trace: E: IHas<string> exposes Get(): string; the call returns abc, printed.
public interface IHas<T>
  method Get(): T;
end IHas;
public class CS: IHas<string>
  protected _v: string;
  public constructor(v: string) _v := v; end constructor;
  public method Get(): string => _v;
end CS;
public class Program
  static method ViaB<E>(e: E): string where E: IHas<string>
    return e.Get();
  end ViaB;
  public static method Main()
    using var d := new CS("abc");
    Console.WriteLine(Program.ViaB(d));
  end Main;
end Program;
