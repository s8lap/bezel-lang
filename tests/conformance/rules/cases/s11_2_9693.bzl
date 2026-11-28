//! case: s11_2_9693
//! doc: spec
//! section: 11.2
//! title: a public property is a witness for the interface property
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2
//! expect: run
//! stdout: x
//! issue: 9794
//! notes: Harvested from the #9794 review (r43-rev-c229-9794, probes v3_iface_getset_impl_auto and r1).
//!   Admitting twin of s11_2_9690 and s11_2_9691: the same program with the property public. Show reads
//!   the property through the interface, so the match is exercised.
module Conf;

public interface IName
  property Name: string;
end IName;

public class C: IName
  public property Name: string := "x";
end C;

public class Program
  public static method Show(n: IName): string
    return n.Name;
  end Show;

  public static method Main()
    using var c := new C();
    Console.WriteLine(Show(c));
  end Main;
end Program;
