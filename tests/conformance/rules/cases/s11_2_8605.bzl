//! case: s11_2_8605
//! doc: spec
//! section: 11.2
//! title: a built-in interface member implemented at another return type is refused
//! rule: A member matches an interface member when it is declared `public`,
//!   has the same name, the same arity (parameter count), the same number of
//!   type parameters of its own (*Generic members* below), the same parameter
//!   modifiers (`ref`, `out`, `owned`, `scoped`), parameter types that are
//!   exactly equal under the interface's substitution, and a return type that
//!   is exactly equal under the interface's substitution
//! cites: 11.2, 12.5
//! expect: reject
//! diagnostic: return types
//! notes: rvm-11327 review, the #11327 axis on a built-in INTERFACE head:
//!   `IEnumerator<T>` declares `readonly property Current: T;`, and a class
//!   implementing `IEnumerator<int>` may not declare `Current` at another type.
module M;
import System;
public class C: IEnumerator<int>
  public property Current: string => "";
  public method MoveNext(): bool => false;
end C;
