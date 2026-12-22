//! case: s9_2_9004
//! doc: spec
//! section: 9.2
//! title: a body-only record with no constructor and an uninitialized member admits no new T()
//! rule: Where one of them has no initializer, `new R()` is a compile error
//!   naming that member
//! cites: 9.2, 22.7
//! expect: reject
//! diagnostic: requires a declared constructor
//! issue: 10232
//! notes: Harvested from the #10232 review. §22.7's implicit parameterless
//!   constructor is stated for the class kind; a body record's own form (spec
//!   v0.368, #10300) needs an initializer on every stored member. The accepting
//!   twins are s9_2_9008 (a declared parameterless constructor) and s9_2_9011
//!   (the member initialized).
module Conf;
// trace: `Value` has no initializer and the record declares no constructor, so
// `new BoxI()` has no form to reach.

public record BoxI
  public Value: int;
end BoxI;

public class Program
  public static method Main()
    var b := new BoxI();
    Console.WriteLine(b.Value);
  end Main;
end Program;
