//! case: s15_4_5307
//! doc: spec
//! section: 15.4
//! title: an annotated Array<int> literal local is indexed at element zero
//! rule: It is well-typed only in a context that provides the target type: a type
//!   annotation, or the parameter type of a method call.
//! cites: 15.1
//! expect: run
//! output: 5
//! issue: 10213
//! notes: Second admitting twin: xs[0] of [5, 6] is 5.
module M;
public class C
  public static method Main()
    var xs: Array<int> := [5, 6];
    Console.WriteLine(xs[0].ToString());
  end Main;
end C;
