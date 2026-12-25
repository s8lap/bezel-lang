//! case: s5_1_6402
//! doc: spec
//! section: 5.1
//! title: an expression-bodied property's int body converts to the property's long? type
//! rule: The two rules compose through at most one `?` on each side (§7.10: `?`
//!   is idempotent): `S` converts to `T?` via `S → T → T?`, so an `int` is
//!   admissible where a `long?` is expected.
//! cites: 5.1, 23.2, 7.2
//! expect: run
//! output: -3
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program Y09, trimmed to
//!   the interface and the class it uses. The property is declared `Q: long?` and
//!   its body is the int field `_n` holding -3: §5.1's rule composes the int to
//!   long with the lift to the nullable form, so the body is admitted in the
//!   long? property and yields the present value -3, which the `??` keeps.
module Conf;

public interface IHas<T>
  readonly property Q: long?;
end IHas;

public class HC<T>: IHas<T>
  private _n: int := -3;

  public property Q: long? => _n;
end HC;

public class Program
  public static method Main()
    using var b := new HC<string>();
    var i: IHas<string> := b;
    Console.WriteLine($"{i.Q ?? 4L}");
  end Main;
end Program;
