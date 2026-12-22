//! case: s9_2_9011
//! doc: spec
//! section: 9.2
//! title: a body record whose member carries an initializer is constructed at zero arguments
//! rule: A body record that declares no constructor and no positional fields is
//!   constructed by `new R()` ...
//!   exactly when each of its instance fields and auto-properties carries an
//!   initializer
//! cites: 9.2, 22.7, 22.8
//! expect: run
//! stdout: 7
//! notes: Harvested from the #10232 review. The question it carried, #10300, is
//!   settled by spec v0.368: a complete set of initializers gives the record its
//!   parameterless form. s9_2_9004 is the member without an initializer.
module Conf;
// trace: `new BoxI2()` names no constructor. The record declares none, and its
// one member carries an initializer, so the form exists and runs it: 7.

public record BoxI2
  public Value: int := 7;
end BoxI2;

public class Program
  public static method Main()
    var b := new BoxI2();
    Console.WriteLine(b.Value);
  end Main;
end Program;
