//! case: s12_7_9906
//! doc: spec
//! section: 12.7
//! title: an ArraySpan<int> operand tested against ArraySpan<long> is rejected
//! rule: Against a value type other than its own or its own nullable form that is not
//!   a type parameter, a concrete value-typed operand is likewise a compile error
//! cites: 12.7
//! expect: reject
//! diagnostic: value-typed operand
//! issue: 10738
//! notes: ArraySpan<T> is a record (stdlib §4.15), a value-typed operand; its type
//!   arguments are part of its type, so ArraySpan<long> is another value type,
//!   like int against long in the spec's own example.
module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [1,2,3];
    var s := a.AsSpan();
    Console.WriteLine(s is ArraySpan<long>);
    return 0;
  end Main;
end Program;
