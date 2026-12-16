//! case: s2_7_6109
//! doc: spec
//! section: 2.7
//! title: a pattern head naming a type in scope resolves against the type
//! rule: **Resolve the leftmost segment `A` as a bare name**: local scope, then the enclosing
//!   type's accessible members
//! cites: 2.7, 19.3
//! expect: run
//! stdout: 2
//! notes: Admitting twin for the #10668 rejection (real qualified type head).
module Q;
public enum Color Red, Green; end Color;
public class Program
  public static method Main()
    var c := Color.Green;
    var n := 0;
    case c of
      Color.Red => n := 1,
      Color.Green => n := 2
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
