//! case: s5_1_6403
//! doc: spec
//! section: 5.1
//! title: an expression-bodied property's type-parameter body converts to the nullable form
//! rule: For any type `T`, `T` implicitly converts to `T?`: for a reference type,
//!   the same reference viewed as nullable (§7.1); for a value type, the
//!   present-value wrapping (§7.2).
//! cites: 5.1, 23.2, 14.1
//! expect: run
//! output: 2.25
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program Y11, trimmed to
//!   the interface and the class it uses. The property is declared `Q: T?` and its
//!   body is the field `_v` of the same type parameter, so at the instantiation
//!   T = double the body is a double and §5.1's nullable conversion wraps it in
//!   the present-value form; the read through the interface yields 2.25, which
//!   the `??` keeps.
module Conf;

public interface IHas<T>
  readonly property Q: T?;
end IHas;

public class HC<T>: IHas<T>
  private _v: T;

  public constructor(v: T)
    _v := v;
  end constructor;

  public property Q: T? => _v;
end HC;

public class Program
  public static method Main()
    using var b := new HC<double>(2.25);
    var i: IHas<double> := b;
    Console.WriteLine($"{i.Q ?? 1.5}");
  end Main;
end Program;
