//! case: s35_8_9693
//! doc: spec
//! section: 35.8
//! title: a choice with a public property of the interface's name implements the interface property
//! rule: providing matching public members per [§10.5](#sec-restrictions)'s enum model
//! cites: 35.8, 10.5, 11.2
//! expect: run
//! stdout: x
//! issue: 9493
//! notes: Harvested from the #9794 / #9493 review (r43-rev-c229-9794, probe v19_choice_public_prop, admitting
//!   twin of s35_8_9690). A value-like choice (no payloads) converts to the interface by boxing (35.8
//!   first bullet), and the box answers through the public property.
module Conf;

public interface IName
  readonly property Name: string;
end IName;

public choice C: IName
  A,
  B;

  public property Name: string => "x";
end C;

public class Program
  public static method Main()
    var n: IName := C.A;
    Console.WriteLine(n.Name);
  end Main;
end Program;
