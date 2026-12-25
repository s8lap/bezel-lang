//! case: s15_1_2_6601
//! doc: spec
//! section: 15.1.2
//! title: two inline arrays of the same type are equal when their elements are pairwise equal
//! rule: Two inline-array values of the same type are equal iff their
//!   elements are pairwise equal under the element type's
//!   equality. Inline arrays follow record-equality discipline:
//!   structural equality grounded in element equality, with no
//!   special cases.
//! cites: 15.1.2
//! expect: run
//! stdout: eq
module Conf;
// trace: Two inline arrays of the same type are equal iff their elements are pairwise equal; v's elements are "alpha" and "beta" and the literal's are s ("alpha") and "beta", so the comparison is true.

public class Program
  public static method Main()
    var v: [2]string := ["alpha", "beta"];
    var s := "alpha";
    if v = [s, "beta"] then
      Console.WriteLine("eq");
    else
      Console.WriteLine("ne");
    end if;
  end Main;
end Program;
