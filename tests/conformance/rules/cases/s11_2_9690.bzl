//! case: s11_2_9690
//! doc: spec
//! section: 11.2
//! title: a class whose only Name property is private does not implement the interface property
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2, 14.2
//! expect: reject
//! diagnostic: public
//! issue: 9794
//! notes: Harvested from the #9794 review (r43-rev-c229-9794, probe r1_private_prop). IName.Name is a read-
//!   write property; C declares a Name property but private, so it is not a matching member. Deletion
//!   test: dropping `: IName` compiles. Admitting twin: s11_2_9693 (the property public).
module Conf;

public interface IName
  property Name: string;
end IName;

public class C: IName
  private property Name: string := "x";
end C;

public class Program
  public static method Main()
    using var c := new C();
  end Main;
end Program;
