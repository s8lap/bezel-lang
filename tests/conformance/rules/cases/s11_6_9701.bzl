//! case: s11_6_9701
//! doc: spec
//! section: 11.6
//! title: a nested type may not use the enclosing type's type parameter
//! rule: The enclosing type's type parameters are therefore **not in scope** in a nested type's
//!   declaration
//! cites: 11.6, 14.1
//! expect: reject
//! diagnostic: a nested type may not use the enclosing type's type parameters
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe q05_nested_field_enclosing_param).
module Conf;
// trace: The enclosing type's type parameters are not in scope in a nested type's declaration (11.6), and `E` is `Outer`'s type parameter, not `Inner`'s. The field `_x: E?` therefore names a type parameter that is not in scope there, and the nested declaration is refused at that line. The accepting twin is s11_6_9702, whose nested type declares the parameter it uses.
public class Outer<E>
  public class Inner
    private _x: E? := null;
  end Inner;
end Outer;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
