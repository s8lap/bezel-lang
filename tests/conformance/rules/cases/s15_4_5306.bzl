//! case: s15_4_5306
//! doc: spec
//! section: 15.4
//! title: a collection literal under a type annotation is indexed after it is typed
//! rule: It is well-typed only in a context that provides the target type: a type
//!   annotation, or the parameter type of a method call.
//! cites: 15.1
//! expect: run
//! output: 8
//! issue: 10213
//! notes: Admitting twin: `var ys: Array<int> := [7, 8]` supplies the target type;
//!   ys[1] is 8.
module M;
public class C
  public static method Main()
    var ys: Array<int> := [7, 8];
    Console.WriteLine(ys[1].ToString());
  end Main;
end C;
