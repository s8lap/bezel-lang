//! case: s11_2_6601
//! doc: spec
//! section: 11.2
//! title: a public property implements an interface property, so the read reaches the class's storage
//! rule: A class implements an interface implicitly: by declaring
//!   matching public members ... A member matches an interface
//!   member when it is declared `public`, has the same name, the
//!   same arity (parameter count), the same number of type
//!   parameters of its own (*Generic members* below), the same
//!   parameter modifiers (`ref`, `out`, `owned`, `scoped`),
//!   parameter types that are exactly equal under the interface's
//!   substitution, and a return type that is exactly equal under
//!   the interface's substitution
//! cites: 11.2, 23.1
//! expect: run
//! stdout: xy
module Conf;
// trace: CQ declares the public property Q, which matches the interface's property; the class therefore implements IQ, and the interface-typed read reaches the class's own storage, which the store filled with ["x","y"].

public interface IQ
  property Q: [2]string get; set; end Q;
end IQ;

public class CQ: IQ
  public property Q: [2]string := ["a", "b"];
end CQ;

public class Program
  public static method Main()
    using var c := new CQ();
    var i: IQ := c;
    c.Q := ["x", "y"];
    var v := i.Q;
    Console.WriteLine($"{v[0]}{v[1]}");
  end Main;
end Program;
