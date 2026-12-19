//! case: s15_4_9005
//! doc: spec
//! section: 15.4
//! title: an imported method's inline-array parameter requires exactly N elements
//! rule: the literal must have exactly N elements
//! cites: 15.1, 2.8.2
//! expect: reject
//! diagnostic: inline-array initializer has 2 element(s) but the type requires exactly 3
//! issue: 10821
//! notes: Harvested from rev-m125; two modules. L9005.Inl takes a [3]int; the literal [1, 2] has two
//!   elements, so the inline array's fixed extent (§15.1: "The list must contain exactly N elements;
//!   mismatch is a compile error.") rejects it. On the pre-#10821 compiler this compiled and then
//!   crashed at run time.
module App;
import Lib;

public class Program
  public static method Main()
    Console.WriteLine(L9005.Inl([1, 2]));
  end Main;
end Program;
