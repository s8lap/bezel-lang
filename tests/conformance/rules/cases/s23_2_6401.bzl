//! case: s23_2_6401
//! doc: spec
//! section: 23.2
//! title: an expression-bodied property's int body converts to the property's long type
//! rule: An expression-bodied property's (or indexer's) body is checked against
//!   the declared type and is a declared-result position for choice-case
//!   constructions (§35.3); a getter's expression body under the property's
//!   declared type (§23.3) is the same position (a setter's body is checked
//!   against no result type and is not).
//! cites: 23.2, 5.1
//! expect: run
//! output: -3
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program Y05, trimmed to
//!   the interface and the class it uses: the shared preamble (the Animal/Dog
//!   hierarchy, the IProd/ISink interfaces, the dictionary record) is dropped, and
//!   the class keeps the field the property's body reads. The property is declared
//!   `Q: long` and its body is the int field `_n` holding -3, so §23.2 checks the
//!   body against the declared type and §5.1's table converts the int to the long
//!   (no information is lost); the read through the interface yields -3.
module Conf;

public interface IHas<T>
  readonly property Q: long;
end IHas;

public class HC<T>: IHas<T>
  private _n: int := -3;

  public property Q: long => _n;
end HC;

public class Program
  public static method Main()
    using var b := new HC<string>();
    var i: IHas<string> := b;
    Console.WriteLine($"{i.Q}");
  end Main;
end Program;
