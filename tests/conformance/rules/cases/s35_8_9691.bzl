//! case: s35_8_9691
//! doc: spec
//! section: 35.8
//! title: a choice listing an interface it supplies no member for is rejected
//! rule: providing matching public members per [§10.5](#sec-restrictions)'s enum model
//! cites: 35.8, 10.5, 14.2
//! expect: reject
//! diagnostic: public
//! issue: 9493
//! notes: Harvested from the #9493 review (r43-rev-c229-9794, probe r3_choice_missing). C lists IFoo and
//!   declares no Bar, so no public member matches IFoo.Bar. Deletion test: dropping `: IFoo` compiles.
//!   Admitting twin: s35_8_0001 (a choice supplying the member).
module Conf;

public interface IFoo
  method Bar(): int;
end IFoo;

public choice C: IFoo
  A,
  B;
end C;

public class Program
  public static method Main()
    var c := C.A;
  end Main;
end Program;
