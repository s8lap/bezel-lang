//! case: s11_2_6602
//! doc: spec
//! section: 11.2
//! title: a record's positional component implements an interface property
//! rule: A class implements an interface implicitly: by declaring
//!   matching public members ... A member matches an interface
//!   member when it is declared `public`, has the same name, the
//!   same arity (parameter count), the same number of type
//!   parameters of its own (*Generic members* below), the same
//!   parameter modifiers (`ref`, `out`, `owned`, `scoped`),
//!   parameter types that are exactly equal under the interface's
//!   substitution, and a return type that is exactly equal under
//!   the interface's substitution
//! cites: 11.2, 9.1
//! expect: run
//! stdout: ab
module Conf;
// trace: RQ's positional component Q is a public member matching the interface's property, so the record implements IQ and the interface-typed read gives ["a","b"].

public interface IQ
  property Q: [2]string get; end Q;
end IQ;

public record RQ(Q: [2]string): IQ;

public class Program
  public static method Main()
    var r := new RQ(["a", "b"]);
    var i: IQ := r;
    var v := i.Q;
    Console.WriteLine($"{v[0]}{v[1]}");
  end Main;
end Program;
