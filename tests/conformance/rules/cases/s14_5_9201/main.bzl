//! case: s14_5_9201
//! doc: spec
//! section: 14.5
//! title: an imported generic's collection-literal argument is admitted when its element converts
//! rule: An argument that contributed no binding — a bare `null`, a collection literal, and the default
//!   value of an omitted optional parameter — neither blocks inference nor escapes the check: it is
//!   checked at the §22.6 applicability check against the substituted signature, like any other
//!   argument
//! cites: 14.5, 15.4, 5.1, 2.8.2
//! expect: run
//! output: 7
//! issue: 10821
//! notes: Harvested from rev-m125; two modules. Accepting twin of s14_5_9200: T is bound to int by the
//!   second argument, the literal [1] is checked against Array<int>, its element converts, and the call
//!   returns 7.
module App;
import Lib;

public class Program
  public static method Main()
    Console.WriteLine(L9001.K([1], 2));
  end Main;
end Program;
