//! case: s11_6_9702
//! doc: spec
//! section: 11.6
//! title: a nested type may use the type parameter it declares itself
//! rule: The enclosing type's type parameters are therefore **not in scope** in a nested type's
//!   declaration
//! cites: 11.6, 14.1
//! expect: run
//! stdout: ok
//! notes: Accepting twin of s11_6_9701 (harvested from the #10636/#10637 review, r46-rev-m162, probe q05_nested_field_enclosing_param): the same nested type, with the parameter it uses declared by the nested type itself.
module Conf;
// trace: The enclosing type's type parameters are not in scope in a nested type's declaration (11.6), and `Outer`'s `E` is not used here: `Inner` declares `F` itself, so `F` is a parameter of the nested declaration and is in scope in it. The field `_x: F?` is therefore a well-formed declaration and the program compiles and runs, printing `ok`.
public class Outer<E>
  public class Inner<F>
    private _x: F? := null;
  end Inner;
end Outer;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
