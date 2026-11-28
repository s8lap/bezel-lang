//! case: s35_8_9690
//! doc: spec
//! section: 35.8
//! title: a choice whose only Name property is private does not implement the interface property
//! rule: providing matching public members per [§10.5](#sec-restrictions)'s enum model
//! cites: 35.8, 10.5, 11.2
//! expect: reject
//! diagnostic: public
//! issue: 9493
//! notes: Harvested from the #9794 / #9493 review (r43-rev-c229-9794, probe r6_choice_private_prop). A choice
//!   conforms by the enum model: matching public members. The private Name property is not a match.
//!   Deletion test: dropping `: IName` compiles. Admitting twin: s35_8_9693.
module Conf;

public interface IName
  readonly property Name: string;
end IName;

public choice C: IName
  A,
  B;

  private property Name: string => "x";
end C;

public class Program
  public static method Main()
    var c := C.A;
  end Main;
end Program;
