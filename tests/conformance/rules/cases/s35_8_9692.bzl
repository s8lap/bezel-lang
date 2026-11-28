//! case: s35_8_9692
//! doc: spec
//! section: 35.8
//! title: a choice listing a derived interface must supply the base interface's members too
//! rule: providing matching public members per [§10.5](#sec-restrictions)'s enum model
//! cites: 35.8, 14.2, 11.2
//! expect: reject
//! diagnostic: public
//! issue: 9493
//! notes: Harvested from the #9493 review (r43-rev-c229-9794, probe r9_choice_iface_extends_missing). C lists
//!   IB, which extends IA; C supplies IB's own B1 but nothing for IA.A1, which a conformer to IB must
//!   also provide (14.2 rule 7: a choice that lists I or any interface extending I). Deletion test:
//!   dropping `: IB` compiles.
module Conf;

public interface IA
  method A1(): int;
end IA;

public interface IB: IA
  method B1(): int;
end IB;

public choice C: IB
  X,
  Y;

  public method B1(): int => 2;
end C;

public class Program
  public static method Main()
    var c := C.X;
  end Main;
end Program;
