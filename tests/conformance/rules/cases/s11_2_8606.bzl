//! case: s11_2_8606
//! doc: spec
//! section: 11.2
//! title: a built-in interface member implemented at its declared return type is admitted
//! rule: A member matches an interface member when it is declared `public`,
//!   has the same name, the same arity (parameter count), the same number of
//!   type parameters of its own (*Generic members* below), the same parameter
//!   modifiers (`ref`, `out`, `owned`, `scoped`), parameter types that are
//!   exactly equal under the interface's substitution, and a return type that
//!   is exactly equal under the interface's substitution
//! cites: 11.2, 12.5
//! expect: run
//! output: 7
//! notes: rvm-11327 review — the accepting twin of s11_2_8605: the same class
//!   with `Current` at the interface's declared type `int`, so the class
//!   conforms. The value is read through the class's own type on purpose: a
//!   read through an `IEnumerator<int>`-typed receiver does not reach a user
//!   class's implementation today (#8474), which is a codegen defect and not
//!   this rule.
module M;
import System;
public class C: IEnumerator<int>
  private _v: int := 7;
  public property Current: int => _v;
  public method MoveNext(): bool => false;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    Console.WriteLine(c.Current);
    return 0;
  end Main;
end Program;
