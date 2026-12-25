//! case: s5_1_6401
//! doc: spec
//! section: 5.1
//! title: an expression-bodied property's uint body converts to the property's long type
//! rule: A value of one type implicitly converts to another when no programmer-visible
//!   information is lost — or, for the floating-point cases noted below, when the
//!   operation is universally safe enough that explicit casts would create
//!   unjustified noise.
//! cites: 5.1, 23.2
//! expect: run
//! output: 4000000000
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program Y06, trimmed to
//!   the interface and the class it uses. The property is declared `Q: long` and
//!   its body is the uint field `_u` holding 4000000000; §23.2 checks the body
//!   against the declared type and §5.1's table converts the uint to the long —
//!   a widening to a strictly larger signed type, so no value is lost — and the
//!   read through the interface yields the long 4000000000.
module Conf;

public interface IHas<T>
  readonly property Q: long;
end IHas;

public class HC<T>: IHas<T>
  private _u: uint := 4000000000u;

  public property Q: long => _u;
end HC;

public class Program
  public static method Main()
    using var b := new HC<string>();
    var i: IHas<string> := b;
    Console.WriteLine($"{i.Q}");
  end Main;
end Program;
