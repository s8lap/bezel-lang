//! case: s11_6_9700
//! doc: spec
//! section: 11.6
//! title: a nested type's where clause may name the nested type's own type parameter
//! rule: The enclosing type's type parameters are therefore **not in scope** in a nested type's
//!   declaration
//! cites: 11.6, 14.2, A.3, 14.1
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe nested_type_own_param_where_admitted).
module Conf;
// trace: The enclosing type's type parameters are not in scope in a nested type's declaration (11.6): `Outer`'s `E` is therefore not nameable inside `Inner`, but `Inner`'s own `E` is declared by `Inner` itself and is in scope in its own declaration. A class declaration's production carries the optional generic-constraint list after its inheritance clause (A.3), so `where E: class` is grammatical on `class Inner<E>`, and `class` names the non-nullable reference types (14.2). The use `Inner<string>` inside `Outer` names the nested type's OWN instantiation: substituting string for `Inner`'s own parameter makes that parameter a `string` (14.1), and had the enclosing `E` been the one in scope the name would have fixed a different arity and been refused. The program runs and prints `ok`.
public class Outer<E>
  public class Inner<E> where E: class
    public constructor() end constructor;
  end Inner;
  public method Make(): owned Inner<string>
    return new Inner<string>();
  end Make;
end Outer;

public class Program
  public static method Main()
    using var o := new Outer<int>();
    using var i := o.Make();
    Console.WriteLine("ok");
  end Main;
end Program;
