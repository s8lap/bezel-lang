//! case: s11_2_9694
//! doc: spec
//! section: 11.2
//! title: a public override property is a witness for the interface property
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2, 12.5
//! expect: run
//! stdout: 3
//! issue: 9794
//! notes: Harvested from the #9794 review (r43-rev-c229-9794, probe v30_virtual_override_prop, admitting
//!   twin). D declares its own public override property Name, which is declared public with the interface
//!   member's name and type, so it matches IName.Name; the call through the interface dispatches to D's
//!   body, 3.
module Conf;

public interface IName
  readonly property Name: int;
end IName;

public class B
  public virtual property Name: int => 1;
end B;

public class D: B, IName
  public override property Name: int => 3;
end D;

public class Program
  public static method Show(n: IName): int
    return n.Name;
  end Show;

  public static method Main()
    using var d := new D();
    Console.WriteLine(Show(d));
  end Main;
end Program;
