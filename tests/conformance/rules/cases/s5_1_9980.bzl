//! case: s5_1_9980
//! doc: spec
//! section: 5.1
//! title: a ref argument does not turn off type checking of the other function value arguments
//! rule: A value of one type implicitly converts to another when no programmer-visible
//!   information is lost
//! cites: 5.1, 27.1
//! expect: reject
//! diagnostic: string
//! issue: 10876
//! notes: Harvested from the rv-9984 review (probe b01).
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int, y: int) => x + y;
    var a := 7;
    Console.WriteLine(g(ref a, "str"));
    return 0;
  end Main;
end Program;
