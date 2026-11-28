//! case: s11_2_9692
//! doc: spec
//! section: 11.2
//! title: a protected property inherited from a base class does not implement the interface property
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2, 12.1
//! expect: reject
//! diagnostic: public
//! issue: 9794
//! notes: Harvested from the #9794 review (r43-rev-c229-9794, probe r2_protected_prop_base). The only Name
//!   property D has is the one inherited from Base, and it is protected, so it is not a matching member
//!   and D lists IName without implementing it. Deletion test: dropping `, IName` compiles.
module Conf;

public interface IName
  readonly property Name: string;
end IName;

public class Base
  protected property Name: string => "b";
end Base;

public class D: Base, IName
end D;

public class Program
  public static method Main()
    using var d := new D();
  end Main;
end Program;
